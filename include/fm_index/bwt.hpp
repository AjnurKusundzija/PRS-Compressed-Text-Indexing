#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace fm_index {

// Encoded alphabet: 0 is the unique sentinel; byte values 0..255 become 1..256.
using BwtSymbol = std::uint16_t;
inline constexpr BwtSymbol bwt_sentinel = 0;
inline constexpr std::size_t bwt_alphabet_size = 257;

// Construct the BWT using the suffix array of this exact text, including the
// implicit sentinel (the format returned by build_suffix_array).
// The caller must supply the correct sorted SA. Size and position bounds are
// checked, but uniqueness and lexicographic order are not revalidated.
// Throws std::invalid_argument for a size mismatch or an out-of-range position;
// std::length_error if the sentinel-inclusive length cannot be represented.
// Empty text with SA {0} returns {bwt_sentinel}. Inputs are not retained/copied.
// Time: O(n); output: n symbols; auxiliary space excluding output: O(1).
std::vector<BwtSymbol> build_bwt(
    std::string_view text,
    const std::vector<std::size_t>& suffix_array);

} // namespace fm_index
