#pragma once

#include "fm_index/c_table.hpp"
#include "fm_index/checkpoint_rank.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace fm_index {

// Sequential, byte-oriented FM-index with checkpoint rank and a full SA.
// Owns all query data; the original text is neither retained nor copied.
class FMIndex {
public:
    // Builds SA -> BWT -> C -> rank once. Empty text is valid.
    // The input text must remain valid only for the duration of this call.
    // checkpoint_spacing must be positive, otherwise throws invalid_argument
    // before constructing the SA. Allocation/size failures propagate.
    explicit FMIndex(std::string_view text, std::size_t checkpoint_spacing = 256);

    // Query methods do not modify or rebuild the index. Empty patterns throw
    // invalid_argument; all other byte sequences (including NUL) are supported.
    // Case-sensitive byte matching; positions are byte offsets, not characters.
    // Count: O(m*B), O(1) auxiliary space, no query-result allocation.
    std::size_t count(std::string_view pattern) const;

    // Returns ascending starting positions, including overlaps. No match -> {}.
    // Time: O(m*B + k log k), output space O(k), for k matches.
    std::vector<std::size_t> locate(std::string_view pattern) const;

    // Batch queries: result[i] answers patterns[i], exactly as count()/locate()
    // would for that pattern. Any empty pattern throws invalid_argument before
    // any work is done. With OpenMP the patterns are distributed over the threads
    // (patterns are independent; the index is only read); the result does not
    // depend on the number of threads. Small batches (< 512 patterns) run serially.
    // The pattern bytes are only borrowed for the duration of the call.
    // count_many: O(sum m_i * B) time, O(patterns) space.
    std::vector<std::size_t> count_many(const std::vector<std::string_view>& patterns) const;

    // locate_many keeps ALL result vectors alive at once: space O(total matches),
    // so a batch of frequent patterns on a large text can be large. Each pattern
    // is sorted independently, as in locate().
    std::vector<std::vector<std::size_t>> locate_many(
        const std::vector<std::string_view>& patterns) const;

    // Original text length, excluding the implicit sentinel.
    std::size_t size() const noexcept { return suffix_array_.size() - 1; }
    std::size_t checkpoint_spacing() const noexcept { return occ_.block_size(); }

private:
    // Declaration order is construction order: C must exist before rank setup.
    std::vector<std::size_t> suffix_array_;
    CTable c_table_{};
    CheckpointRank occ_;
};

} // namespace fm_index
