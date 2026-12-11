#pragma once

#include "fm_index/bwt.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace fm_index {

// Rank over an owned BWT, using cumulative counters every block_size symbols.
// Only symbols present in the BWT get checkpoint columns. Symbols remain in the
// original encoded alphabet (0..256); the column mapping is internal.
// Internally the BWT is stored as one byte per symbol (symbol - 1); the single
// sentinel is kept as a position and never scanned.
class CheckpointRank {
public:
    // Pass an lvalue to copy the BWT, or std::move(bwt) to transfer its buffer.
    // Requires block_size > 0, symbols in 0..256, and exactly one sentinel.
    // Throws std::invalid_argument for these violations, std::length_error if
    // the checkpoint storage cannot be represented/allocated by a vector.
    // Does not check whether the input is a genuine BWT of a text.
    // Construction: O(n + alphabet_size + q*sigma), where q = floor(n/B)+1,
    // B = block_size, and sigma is the number of present symbols.
    // With OpenMP, the BWT is split into one chunk of whole blocks per thread:
    // pass 1 validates, packs and counts each chunk in parallel, a serial prefix
    // sum turns the chunk histograms into starting offsets, and pass 2 fills the
    // checkpoint rows of each chunk in parallel. The result is identical for any
    // number of threads. Extra space: one ~2 KB histogram per thread.
    explicit CheckpointRank(std::vector<BwtSymbol> bwt, std::size_t block_size = 256);

    // Count symbol in BWT[0, end). end may be 0 or size().
    // A valid but absent symbol returns 0. An invalid symbol or end > size()
    // throws std::out_of_range. Scans at most B-1 symbols after one checkpoint.
    std::size_t rank(BwtSymbol symbol, std::size_t end) const;

    // Returns {rank(symbol, begin), rank(symbol, end)} for begin <= end.
    // Cheaper than two rank() calls: shares validation and, when both ends lie
    // in the same block, scans only the symbols between them.
    // Throws std::out_of_range for an invalid symbol, begin > end or end > size().
    std::pair<std::size_t, std::size_t> rank_pair(
        BwtSymbol symbol, std::size_t begin, std::size_t end) const;

    std::size_t size() const noexcept { return bytes_.size(); }
    std::size_t block_size() const noexcept { return block_size_; }
    std::size_t alphabet_size() const noexcept { return alphabet_size_; }
    std::size_t checkpoint_count() const noexcept {
        return checkpoints_.size() / alphabet_size_;
    }

private:
    // Occurrences of symbol (not the sentinel) in BWT[begin, end).
    std::size_t count_range(BwtSymbol symbol, std::size_t begin, std::size_t end) const noexcept;

    // bytes_[i] = BWT[i] - 1; at sentinel_position_ it holds a placeholder.
    std::vector<std::uint8_t> bytes_;
    std::size_t sentinel_position_ = 0;
    std::size_t block_size_;
    std::size_t alphabet_size_ = 0;
    // Value bwt_alphabet_size means absent, not a valid compact column.
    std::array<std::size_t, bwt_alphabet_size> columns_{};
    // Flat, checkpoint-major layout: [checkpoint * alphabet_size_ + column].
    std::vector<std::size_t> checkpoints_;
};

} // namespace fm_index