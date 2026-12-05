#pragma once

#include "fm_index/bwt.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace fm_index {

// C[s] is the number of encoded symbols strictly smaller than s.
// Index with encoded BWT symbols (0..256), not raw byte values.
using CTable = std::array<std::size_t, bwt_alphabet_size>;

// Count BWT symbols, then compute exclusive prefix sums of their frequencies.
// Requires symbols in 0..256 and exactly one sentinel; otherwise throws
// std::invalid_argument. Does not validate that the sequence is a genuine BWT.
// Input is neither copied nor retained. Time: O(n + alphabet_size).
// Output: alphabet_size counters; no input-sized scratch. With OpenMP, symbols
// are counted in parallel into one histogram per thread (~2 KB each), then merged.
CTable build_c_table(const std::vector<BwtSymbol>& bwt);

} // namespace fm_index
