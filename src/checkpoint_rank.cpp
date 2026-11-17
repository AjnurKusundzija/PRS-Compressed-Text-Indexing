#include "fm_index/checkpoint_rank.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

// SSE2 is baseline on x86-64. MSVC does not define __SSE2__, so test its macros.
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define FM_INDEX_USE_SSE2 1
#include <emmintrin.h>
#endif

namespace fm_index {
namespace {

// The packed byte array stores BWT symbols as (symbol - 1), which assumes the
// sentinel is symbol 0 and byte b is encoded as b + 1.
static_assert(bwt_sentinel == 0 && bwt_alphabet_size == 257,
              "CheckpointRank assumes sentinel 0 and bytes encoded as byte + 1");

// The sentinel's byte slot holds this placeholder: byte 255, i.e. symbol 256.
// Symbol 256 is the only one whose counts need a correction for that slot.
constexpr std::uint8_t placeholder_byte = 255;
constexpr BwtSymbol placeholder_symbol = 256;

std::size_t count_equal(const std::uint8_t* data, std::size_t n, std::uint8_t value) noexcept {
#if defined(FM_INDEX_USE_SSE2)
    if (n >= 16) {
        const __m128i needle = _mm_set1_epi8(static_cast<char>(value));
        const __m128i zero = _mm_setzero_si128();
        __m128i total = zero;
        std::size_t i = 0;
        // A byte lane can absorb up to 255 matches before overflowing, so
        // widen with SAD at least every 255 vectors.
        while (n - i >= 16) {
            const std::size_t vectors = std::min<std::size_t>((n - i) / 16, 255);
            __m128i acc = zero;
            for (std::size_t k = 0; k < vectors; ++k) {
                const __m128i chunk = _mm_loadu_si128(
                    reinterpret_cast<const __m128i*>(data + i + 16 * k));
                acc = _mm_sub_epi8(acc, _mm_cmpeq_epi8(chunk, needle));
            }
            total = _mm_add_epi64(total, _mm_sad_epu8(acc, zero));
            i += vectors * 16;
        }
        // Tail: re-read the last 16 bytes and mask out lanes already counted.
        const std::size_t rest = n - i;
        if (rest != 0) {
            alignas(16) static const std::uint8_t mask_table[32] = {
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                255, 255, 255, 255, 255, 255, 255, 255,
                255, 255, 255, 255, 255, 255, 255, 255};
            const __m128i chunk = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(data + n - 16));
            const __m128i mask = _mm_loadu_si128(
                reinterpret_cast<const __m128i*>(mask_table + rest));
            const __m128i hits = _mm_and_si128(_mm_cmpeq_epi8(chunk, needle), mask);
            total = _mm_add_epi64(total, _mm_sad_epu8(_mm_sub_epi8(zero, hits), zero));
        }
        alignas(16) std::uint64_t lanes[2];
        _mm_store_si128(reinterpret_cast<__m128i*>(lanes), total);
        return static_cast<std::size_t>(lanes[0] + lanes[1]);
    }
#endif
    std::size_t result = 0;
    for (std::size_t i = 0; i < n; ++i) {
        result += data[i] == value;
    }
    return result;
}

} // namespace

CheckpointRank::CheckpointRank(std::vector<BwtSymbol> bwt, std::size_t block_size)
    : block_size_(block_size) {
    if (block_size_ == 0) {
        throw std::invalid_argument("Checkpoint block size must be positive");
    }

    // Pass 1: validate, pack to bytes and count frequencies. Four independent
    // histograms avoid a store-to-load dependency chain on repeated symbols.
    const std::size_t n = bwt.size();
    bytes_.resize(n);
    std::array<std::array<std::size_t, bwt_alphabet_size>, 4> parts{};
    std::size_t sentinel_count = 0;
    const auto take = [&](std::size_t i, std::array<std::size_t, bwt_alphabet_size>& histogram) {
        const BwtSymbol symbol = bwt[i];
        if (symbol >= bwt_alphabet_size) {
            throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
        }
        if (symbol == bwt_sentinel) {
            ++sentinel_count;
            sentinel_position_ = i;
            bytes_[i] = placeholder_byte;
        } else {
            bytes_[i] = static_cast<std::uint8_t>(symbol - 1U);
        }
        ++histogram[symbol];
    };
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        take(i, parts[0]);
        take(i + 1, parts[1]);
        take(i + 2, parts[2]);
        take(i + 3, parts[3]);
    }
    for (; i < n; ++i) {
        take(i, parts[0]);
    }
    if (sentinel_count != 1) {
        throw std::invalid_argument("BWT must contain exactly one sentinel");
    }
    bwt = std::vector<BwtSymbol>();  // release the wide copy early

    columns_.fill(bwt_alphabet_size);
    for (std::size_t symbol = 0; symbol < bwt_alphabet_size; ++symbol) {
        const std::size_t frequency =
            parts[0][symbol] + parts[1][symbol] + parts[2][symbol] + parts[3][symbol];
        if (frequency != 0) {
            columns_[symbol] = alphabet_size_++;
        }
    }

    // Include the empty prefix checkpoint, plus every complete block boundary.
    // Check before adding/multiplying to avoid overflow for extreme inputs.
    const std::size_t complete_blocks = n / block_size_;
    if (complete_blocks >= checkpoints_.max_size() / alphabet_size_) {
        throw std::length_error("Checkpoint table is too large");
    }
    checkpoints_.resize((complete_blocks + 1) * alphabet_size_, 0);

    // Pass 2: cumulative counters per checkpoint. Byte values with no column
    // (absent symbols, possibly the placeholder) share a dummy column that is
    // never read.
    std::array<std::uint16_t, 256> byte_column{};
    for (std::size_t b = 0; b < 256; ++b) {
        const std::size_t column = columns_[b + 1];
        byte_column[b] = static_cast<std::uint16_t>(
            column == bwt_alphabet_size ? alphabet_size_ : column);
    }
    const std::size_t placeholder_column = columns_[placeholder_symbol];
    std::array<std::array<std::size_t, bwt_alphabet_size + 1>, 4> running{};
    for (std::size_t checkpoint = 1; checkpoint <= complete_blocks; ++checkpoint) {
        const std::uint8_t* block = bytes_.data() + (checkpoint - 1) * block_size_;
        std::size_t k = 0;
        for (; k + 4 <= block_size_; k += 4) {
            ++running[0][byte_column[block[k]]];
            ++running[1][byte_column[block[k + 1]]];
            ++running[2][byte_column[block[k + 2]]];
            ++running[3][byte_column[block[k + 3]]];
        }
        for (; k < block_size_; ++k) {
            ++running[0][byte_column[block[k]]];
        }
        std::size_t* row = checkpoints_.data() + checkpoint * alphabet_size_;
        for (std::size_t column = 0; column < alphabet_size_; ++column) {
            row[column] = running[0][column] + running[1][column] +
                          running[2][column] + running[3][column];
        }
        // The sentinel's placeholder was counted as symbol 256 once passed.
        if (placeholder_column != bwt_alphabet_size &&
            sentinel_position_ < checkpoint * block_size_) {
            --row[placeholder_column];
        }
    }
}

std::size_t CheckpointRank::count_range(
    BwtSymbol symbol, std::size_t begin, std::size_t end) const noexcept {
    std::size_t count = count_equal(
        bytes_.data() + begin, end - begin, static_cast<std::uint8_t>(symbol - 1U));
    if (symbol == placeholder_symbol && begin <= sentinel_position_ && sentinel_position_ < end) {
        --count;
    }
    return count;
}

std::size_t CheckpointRank::rank(BwtSymbol symbol, std::size_t end) const {
    if (symbol >= bwt_alphabet_size) {
        throw std::out_of_range("Rank symbol is outside the encoded alphabet");
    }
    if (end > bytes_.size()) {
        throw std::out_of_range("Rank end is outside the BWT");
    }
    if (symbol == bwt_sentinel) {
        return end > sentinel_position_ ? 1 : 0;
    }
    const std::size_t column = columns_[symbol];
    if (column == bwt_alphabet_size) {
        return 0;
    }

    const std::size_t checkpoint = end / block_size_;
    return checkpoints_[checkpoint * alphabet_size_ + column] +
           count_range(symbol, checkpoint * block_size_, end);
}

std::pair<std::size_t, std::size_t> CheckpointRank::rank_pair(
    BwtSymbol symbol, std::size_t begin, std::size_t end) const {
    if (symbol >= bwt_alphabet_size) {
        throw std::out_of_range("Rank symbol is outside the encoded alphabet");
    }
    if (begin > end || end > bytes_.size()) {
        throw std::out_of_range("Rank range is outside the BWT");
    }
    if (symbol == bwt_sentinel) {
        return {begin > sentinel_position_ ? 1 : 0, end > sentinel_position_ ? 1 : 0};
    }
    const std::size_t column = columns_[symbol];
    if (column == bwt_alphabet_size) {
        return {0, 0};
    }

    const std::size_t begin_checkpoint = begin / block_size_;
    const std::size_t end_checkpoint = end / block_size_;
    const std::size_t first = checkpoints_[begin_checkpoint * alphabet_size_ + column] +
                              count_range(symbol, begin_checkpoint * block_size_, begin);
    const std::size_t second = begin_checkpoint == end_checkpoint
        ? first + count_range(symbol, begin, end)
        : checkpoints_[end_checkpoint * alphabet_size_ + column] +
              count_range(symbol, end_checkpoint * block_size_, end);
    return {first, second};
}

} // namespace fm_index