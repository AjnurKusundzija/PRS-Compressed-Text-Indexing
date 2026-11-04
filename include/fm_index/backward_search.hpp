#pragma once

#include "fm_index/c_table.hpp"
#include "fm_index/checkpoint_rank.hpp"

#include <cstddef>
#include <string_view>

namespace fm_index {

// Half-open interval of matching suffix array rows, not text positions.
struct SearchInterval {
    std::size_t begin = 0;
    std::size_t end = 0;

    std::size_t size() const noexcept { return end - begin; }
    bool empty() const noexcept { return begin == end; }
};

// Search a nonempty raw-byte pattern from right to left. Encode bytes internally
// using byte + 1, so a literal '$' or NUL is not the sentinel.
// c_table and occ must describe the same valid indexed text; this precondition
// is not revalidated per query. No text or suffix array is needed for searching.
// Returns [begin, end) of matching SA rows; no match returns {0, 0}.
// Overlapping occurrences are included. Empty pattern throws invalid_argument.
// Time: O(m * B) worst case for pattern length m and checkpoint spacing B.
// Auxiliary space: O(1), without allocating/copying the pattern or the index.
SearchInterval backward_search(
    std::string_view pattern,
    const CTable& c_table,
    const CheckpointRank& occ);

} // namespace fm_index
