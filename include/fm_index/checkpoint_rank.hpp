#pragma once

#include "fm_index/bwt.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace fm_index {

// Rank over an owned BWT, using cumulative counters every block_size symbols.
// Only symbols present in the BWT get checkpoint columns. Symbols remain in the
// original encoded alphabet (0..256); the column mapping is internal.
class CheckpointRank {
public:
    // Pass an lvalue to copy the BWT, or std::move(bwt) to transfer its buffer.
    // Requires block_size > 0, symbols in 0..256, and exactly one sentinel.
    // Throws std::invalid_argument for these violations, std::length_error if
    // the checkpoint storage cannot be represented/allocated by a vector.
    // Does not check whether the input is a genuine BWT of a text.
    // Construction: O(n + alphabet_size + q*sigma), where q = floor(n/B)+1,
    // B = block_size, and sigma is the number of present symbols.
    explicit CheckpointRank(std::vector<BwtSymbol> bwt, std::size_t block_size = 256);

    // Count symbol in BWT[0, end). end may be 0 or size().
    // A valid but absent symbol returns 0. An invalid symbol or end > size()
    // throws std::out_of_range. Scans at most B-1 symbols after one checkpoint.
    std::size_t rank(BwtSymbol symbol, std::size_t end) const;

    std::size_t size() const noexcept { return bwt_.size(); }
    std::size_t block_size() const noexcept { return block_size_; }
    std::size_t alphabet_size() const noexcept { return alphabet_size_; }
    std::size_t checkpoint_count() const noexcept {
        return checkpoints_.size() / alphabet_size_;
    }

private:
    std::vector<BwtSymbol> bwt_;
    std::size_t block_size_;
    std::size_t alphabet_size_ = 0;
    // Value bwt_alphabet_size means absent, not a valid compact column.
    std::array<std::size_t, bwt_alphabet_size> columns_{};
    // Flat, checkpoint-major layout: [checkpoint * alphabet_size_ + column].
    std::vector<std::size_t> checkpoints_;
};

} // namespace fm_index
