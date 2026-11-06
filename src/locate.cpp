#include "fm_index/locate.hpp"

#include <algorithm>
#include <stdexcept>

namespace fm_index {

std::vector<std::size_t> locate(
    const std::vector<std::size_t>& suffix_array,
    SearchInterval matches) {
    if (suffix_array.empty()) {
        throw std::invalid_argument("Suffix array must include a sentinel position");
    }
    if (matches.begin > matches.end) {
        throw std::invalid_argument("Search interval must not be reversed");
    }
    if (matches.end > suffix_array.size()) {
        throw std::out_of_range("Search interval is outside the suffix array");
    }

    std::vector<std::size_t> positions;
    positions.reserve(matches.size());
    const std::size_t text_size = suffix_array.size() - 1;
    for (std::size_t row = matches.begin; row < matches.end; ++row) {
        const std::size_t position = suffix_array[row];
        // A nonempty raw-byte pattern can never match the sentinel suffix.
        if (position >= text_size) {
            throw std::invalid_argument("Selected SA position is not inside the original text");
        }
        positions.push_back(position);
    }
    // SA order is suffix order; callers receive positions in original-text order.
    std::sort(positions.begin(), positions.end());
    return positions;
}

} // namespace fm_index
