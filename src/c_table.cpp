#include "fm_index/c_table.hpp"

#include <stdexcept>

namespace fm_index {

CTable build_c_table(const std::vector<BwtSymbol>& bwt) {
    CTable table{};
    for (BwtSymbol symbol : bwt) {
        if (symbol >= bwt_alphabet_size) {
            throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
        }
        ++table[symbol];
    }
    if (table[bwt_sentinel] != 1) {
        throw std::invalid_argument("BWT must contain exactly one sentinel");
    }

    // Replace each frequency with the sum of frequencies before it.
    // Save the frequency before overwriting it; no second table is needed.
    std::size_t smaller_symbols = 0;
    for (std::size_t symbol = 0; symbol < table.size(); ++symbol) {
        const std::size_t frequency = table[symbol];
        table[symbol] = smaller_symbols;
        smaller_symbols += frequency;
    }
    return table;
}

} // namespace fm_index
