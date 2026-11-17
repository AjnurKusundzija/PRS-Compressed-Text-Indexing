#include "fm_index/bwt.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

#ifndef FM_INDEX_UNROLL_FACTOR
#define FM_INDEX_UNROLL_FACTOR 1
#endif

#ifndef FM_INDEX_PREFETCH_DISTANCE
#define FM_INDEX_PREFETCH_DISTANCE 0
#endif

#if FM_INDEX_PREFETCH_DISTANCE > 0
#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <xmmintrin.h>
#define FM_INDEX_PREFETCH(address) \
    _mm_prefetch(reinterpret_cast<const char*>(address), _MM_HINT_T0)
#elif defined(__GNUC__) || defined(__clang__)
#define FM_INDEX_PREFETCH(address) __builtin_prefetch(address, 0, 3)
#else
#define FM_INDEX_PREFETCH(address) ((void)0)
#endif
#endif

namespace fm_index {
namespace {

template <class Function, std::size_t... offsets>
inline void expand_unrolled(Function&& function, std::index_sequence<offsets...>) {
    (function(offsets), ...);
}

} // namespace

std::vector<BwtSymbol> build_bwt(
    std::string_view text,
    const std::vector<std::size_t>& suffix_array) {
    if (text.size() == std::numeric_limits<std::size_t>::max()) {
        throw std::length_error("Text is too large to append a sentinel");
    }
    const std::size_t n = text.size() + 1;
    if (suffix_array.size() != n) {
        throw std::invalid_argument("Suffix array size must equal text size plus one");
    }

    std::vector<BwtSymbol> bwt(n);
#if FM_INDEX_UNROLL_FACTOR == 1 && FM_INDEX_PREFETCH_DISTANCE == 0
    for (std::size_t row = 0; row < n; ++row) {
        const std::size_t position = suffix_array[row];
        if (position > text.size()) {
            throw std::invalid_argument("Suffix array position is outside the text");
        }
        // The sentinel precedes position 0 in the cyclic, terminated text.
        // Otherwise position - 1 is always a byte of the original text.
        bwt[row] = position == 0
            ? bwt_sentinel
            : static_cast<BwtSymbol>(static_cast<unsigned char>(text[position - 1]) + 1U);
    }
#else
    const auto build_row = [&](std::size_t row) {
#if FM_INDEX_PREFETCH_DISTANCE > 0
        if (n - row > FM_INDEX_PREFETCH_DISTANCE) {
            const std::size_t future_position =
                suffix_array[row + FM_INDEX_PREFETCH_DISTANCE];
            // Validate before forming the address. The normal iteration still
            // reports malformed suffix arrays through the existing exception.
            if (future_position != 0 && future_position <= text.size()) {
                FM_INDEX_PREFETCH(text.data() + future_position - 1);
            }
        }
#endif
        const std::size_t position = suffix_array[row];
        if (position > text.size()) {
            throw std::invalid_argument("Suffix array position is outside the text");
        }
        bwt[row] = position == 0
            ? bwt_sentinel
            : static_cast<BwtSymbol>(static_cast<unsigned char>(text[position - 1]) + 1U);
    };

    std::size_t row = 0;
#if FM_INDEX_UNROLL_FACTOR != 1
    constexpr auto offsets = std::make_index_sequence<FM_INDEX_UNROLL_FACTOR>{};
    for (; n - row >= FM_INDEX_UNROLL_FACTOR; row += FM_INDEX_UNROLL_FACTOR) {
        expand_unrolled([&](std::size_t offset) { build_row(row + offset); }, offsets);
    }
#endif
    for (; row < n; ++row) {
        build_row(row);
    }
#endif
    return bwt;
}

} // namespace fm_index
