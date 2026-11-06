#include "fm_index/c_table.hpp"
#include "fm_index/suffix_array.hpp"

#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::size_t checked_cases = 0;

// Independent oracle: for every symbol, directly count smaller symbols in the
// original text plus its implicit sentinel, without a histogram/prefix sum.
void check_text(std::string_view text) {
    const auto sa = fm_index::build_suffix_array(text);
    const auto bwt = fm_index::build_bwt(text, sa);
    const auto table = fm_index::build_c_table(bwt);
    for (std::size_t symbol = 0; symbol < table.size(); ++symbol) {
        std::size_t expected = symbol == 0 ? 0 : 1;
        for (char value : text) {
            if (static_cast<unsigned char>(value) + 1U < symbol) {
                ++expected;
            }
        }
        if (table[symbol] != expected) {
            throw std::runtime_error("C table mismatch, case " + std::to_string(checked_cases)
                                     + ", symbol " + std::to_string(symbol));
        }
    }

    // C[s] must also equal the first SA row whose leading symbol is >= s.
    // This verifies its interpretation as the boundary in sorted first column F,
    // including symbols absent from the text.
    std::size_t row = 0;
    for (std::size_t symbol = 0; symbol < table.size(); ++symbol) {
        while (row < sa.size()) {
            const std::size_t position = sa[row];
            const std::size_t leading = position == text.size() ? 0
                : static_cast<std::size_t>(static_cast<unsigned char>(text.at(position))) + 1;
            if (leading >= symbol) {
                break;
            }
            ++row;
        }
        if (table[symbol] != row) {
            throw std::runtime_error("C table does not match suffix array boundaries");
        }
    }
    ++checked_cases;
}

void exhaustive(std::string& text, std::size_t remaining) {
    check_text(text);
    if (remaining == 0) {
        return;
    }
    for (char value : std::string_view("abc")) {
        text.push_back(value);
        exhaustive(text, remaining - 1);
        text.pop_back();
    }
}

void expect_invalid(const std::vector<fm_index::BwtSymbol>& bwt) {
    try {
        (void)fm_index::build_c_table(bwt);
    } catch (const std::invalid_argument&) {
        ++checked_cases;
        return;
    }
    throw std::runtime_error("Expected invalid_argument for malformed BWT symbols");
}

} // namespace

int main() {
    try {
        const auto sa = fm_index::build_suffix_array("banana");
        const auto bwt = fm_index::build_bwt("banana", sa);
        const auto table = fm_index::build_c_table(bwt);
        if (table[0] != 0 || table[98] != 1 || table[99] != 4 || table[111] != 5
            || table[100] != 5 || table[256] != 7) {
            throw std::runtime_error("Known banana C table mismatch");
        }
        ++checked_cases;

        check_text("");
        check_text("A");
        check_text("BANANA");
        check_text("MUJOIFATA");
        check_text("AAAA");
        check_text("abababababa");
        check_text("$a$$");
        check_text(u8"čšćđž banana č");
        check_text(std::string_view("\0\xff\x80\0\x7f\xff", 6));

        std::string text;
        for (unsigned int value = 0; value < 256; ++value) {
            text.push_back(static_cast<char>(static_cast<unsigned char>(value)));
        }
        check_text(text);
        check_text(text + text);

        text.clear();
        exhaustive(text, 7);
        std::mt19937 generator(20261106U);
        for (std::size_t trial = 0; trial < 1000; ++trial) {
            text.resize(generator() % 257U);
            const unsigned int alphabet = trial % 2 == 0 ? 4U : 256U;
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            check_text(text);
        }
        // Frequencies and cumulative counts must not overflow 16-bit symbols.
        check_text(std::string(70000, 'x'));

        expect_invalid({});
        expect_invalid({1});
        expect_invalid({0, 0});
        expect_invalid({0, 257});
        expect_invalid({0, std::numeric_limits<fm_index::BwtSymbol>::max()});

        std::cout << "Passed " << checked_cases << " C table cases\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
