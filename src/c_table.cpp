#include "fm_index/c_table.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace fm_index {

CTable build_c_table(const std::vector<BwtSymbol>& bwt) {
    CTable table{};
    // Four independent histograms avoid a store-to-load dependency chain when
    // the same symbol repeats (the alphabet is small, so this is common).
    std::array<std::array<std::size_t, bwt_alphabet_size>, 4> parts{};
    const std::size_t n = bwt.size();
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        const BwtSymbol a = bwt[i];
        const BwtSymbol b = bwt[i + 1];
        const BwtSymbol c = bwt[i + 2];
        const BwtSymbol d = bwt[i + 3];
        if (std::max(std::max(a, b), std::max(c, d)) >= bwt_alphabet_size) {
            throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
        }
        ++parts[0][a];
        ++parts[1][b];
        ++parts[2][c];
        ++parts[3][d];
    }
    for (; i < n; ++i) {
        if (bwt[i] >= bwt_alphabet_size) {
            throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
        }
        ++parts[0][bwt[i]];
    }
    for (std::size_t symbol = 0; symbol < bwt_alphabet_size; ++symbol) {
        table[symbol] = parts[0][symbol] + parts[1][symbol] + parts[2][symbol] + parts[3][symbol];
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