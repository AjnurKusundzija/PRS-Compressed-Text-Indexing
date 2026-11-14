#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace fm_index {

using SortProgress = void (*)(std::size_t round, std::size_t maximum_rounds);

// Sort suffixes of text followed by an implicit, unique minimum sentinel.
// Bytes are compared as unsigned values; text may contain any byte, including NUL.
// Returns text.size() + 1 positions, with text.size() (the sentinel) first.
// Empty input returns {0}. The input is neither modified nor retained.
// Time: O(n log n); auxiliary space: O(n), where n = text.size() + 1.
std::vector<std::size_t> build_suffix_array(std::string_view text, SortProgress progress = nullptr);

} // namespace fm_index
