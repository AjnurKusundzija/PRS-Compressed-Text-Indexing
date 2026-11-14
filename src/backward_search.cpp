#include "fm_index/backward_search.hpp"

#include <stdexcept>

namespace fm_index {

SearchInterval backward_search(
    std::string_view pattern,
    const CTable& c_table,
    const CheckpointRank& occ) {
    if (pattern.empty()) {
        throw std::invalid_argument("Search pattern must not be empty");
    }
    // occ.size() includes one sentinel, which no raw-byte pattern can contain.
    if (pattern.size() > occ.size() - 1) {
        return {};
    }

    SearchInterval interval{0, occ.size()};
    for (std::size_t i = pattern.size(); i > 0; --i) {
        const auto symbol = static_cast<BwtSymbol>(
            static_cast<unsigned char>(pattern[i - 1]) + 1U);

        // Extend matches of the processed pattern suffix by symbol on the left.
        const auto ranks = occ.rank_pair(symbol, interval.begin, interval.end);
        const std::size_t begin = c_table[symbol] + ranks.first;
        const std::size_t end = c_table[symbol] + ranks.second;
        if (begin == end) {
            return {};
        }
        interval = {begin, end};
    }
    return interval;
}

} // namespace fm_index