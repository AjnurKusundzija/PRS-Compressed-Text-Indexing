#include "fm_index/checkpoint_rank.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace fm_index {

CheckpointRank::CheckpointRank(std::vector<BwtSymbol> bwt, std::size_t block_size)
    : bwt_(std::move(bwt)), block_size_(block_size) {
    if (block_size_ == 0) {
        throw std::invalid_argument("Checkpoint block size must be positive");
    }

    std::array<std::size_t, bwt_alphabet_size> frequencies{};
    for (BwtSymbol symbol : bwt_) {
        if (symbol >= bwt_alphabet_size) {
            throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
        }
        ++frequencies[symbol];
    }
    if (frequencies[bwt_sentinel] != 1) {
        throw std::invalid_argument("BWT must contain exactly one sentinel");
    }

    columns_.fill(bwt_alphabet_size);
    for (std::size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        if (frequencies[symbol] != 0) {
            columns_[symbol] = alphabet_size_++;
        }
    }

    // Include the empty prefix checkpoint, plus every complete block boundary.
    // Check before adding/multiplying to avoid overflow for extreme inputs.
    const std::size_t complete_blocks = bwt_.size() / block_size_;
    if (complete_blocks >= checkpoints_.max_size() / alphabet_size_) {
        throw std::length_error("Checkpoint table is too large");
    }
    checkpoints_.resize((complete_blocks + 1) * alphabet_size_, 0);

    std::array<std::size_t, bwt_alphabet_size> counts{};
    std::size_t checkpoint = 1;
    std::size_t remaining = block_size_;
    for (BwtSymbol symbol : bwt_) {
        ++counts[columns_[symbol]];
        if (--remaining == 0) {
            std::copy_n(counts.data(), alphabet_size_,
                        checkpoints_.data() + checkpoint * alphabet_size_);
            ++checkpoint;
            remaining = block_size_;
        }
    }
}

std::size_t CheckpointRank::rank(BwtSymbol symbol, std::size_t end) const {
    if (symbol >= bwt_alphabet_size) {
        throw std::out_of_range("Rank symbol is outside the encoded alphabet");
    }
    if (end > bwt_.size()) {
        throw std::out_of_range("Rank end is outside the BWT");
    }
    const std::size_t column = columns_[symbol];
    if (column == bwt_alphabet_size) {
        return 0;
    }

    const std::size_t checkpoint = end / block_size_;
    std::size_t result = checkpoints_[checkpoint * alphabet_size_ + column];
    const std::size_t begin = checkpoint * block_size_;
    for (std::size_t i = begin; i < end; ++i) {
        if (bwt_[i] == symbol) {
            ++result;
        }
    }
    return result;
}

} // namespace fm_index
