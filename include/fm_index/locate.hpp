#pragma once

#include "fm_index/backward_search.hpp"

#include <cstddef>
#include <vector>

namespace fm_index {

// Convert a backward-search SA interval into ascending, zero-based byte
// positions in the original text, including overlapping occurrences.
// The SA must be the valid sentinel-inclusive array used for this search.
// It is not copied or revalidated in full; only selected positions are checked.
// An empty interval returns an empty vector. Selected sentinel/out-of-range
// positions, an empty SA or reversed interval throw std::invalid_argument;
// interval.end > suffix_array.size() throws std::out_of_range.
// Time: O(k log k) for k matches; output space O(k). No text/BWT is needed.
// With OpenMP (and more than one thread), large intervals are copied in parallel
// and sorted by a task-based merge sort; this needs k extra elements of scratch
// space. The result is identical to the serial one.
std::vector<std::size_t> locate(
    const std::vector<std::size_t>& suffix_array,
    SearchInterval matches);

} // namespace fm_index
