#include "fm_index/bwt.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::size_t checked_cases = 0;

// Independent small-input oracle: explicitly compare full cyclic rotations,
// then collect their last symbols. Does not use the production suffix array.
std::vector<fm_index::BwtSymbol> reference_bwt(std::string_view text) {
    std::vector<fm_index::BwtSymbol> terminated;
    for (char value : text) {
        terminated.push_back(static_cast<fm_index::BwtSymbol>(
            static_cast<unsigned char>(value) + 1U));
    }
    terminated.push_back(0);
    const std::size_t n = terminated.size();
    std::vector<std::size_t> rotations(n);
    std::iota(rotations.begin(), rotations.end(), std::size_t{0});
    std::sort(rotations.begin(), rotations.end(), [&](std::size_t left, std::size_t right) {
        for (std::size_t offset = 0; offset < n; ++offset) {
            const auto a = terminated[(left + offset) % n];
            const auto b = terminated[(right + offset) % n];
            if (a != b) {
                return a < b;
            }
        }
        return false;
    });
    std::vector<fm_index::BwtSymbol> result;
    for (std::size_t position : rotations) {
        result.push_back(terminated[(position + n - 1) % n]);
    }
    return result;
}

void check(std::string_view text, const std::vector<fm_index::BwtSymbol>& expected) {
    const auto sa = fm_index::build_suffix_array(text);
    const auto actual = fm_index::build_bwt(text, sa);
    if (actual != expected) {
        throw std::runtime_error("BWT mismatch, case " + std::to_string(checked_cases));
    }
    // A BWT is a permutation of the terminated text's symbols.
    std::array<std::size_t, 257> expected_counts{};
    std::array<std::size_t, 257> actual_counts{};
    expected_counts[0] = 1;
    for (char value : text) {
        ++expected_counts[static_cast<unsigned char>(value) + 1U];
    }
    for (auto value : actual) {
        if (value > 256) {
            throw std::runtime_error("BWT symbol outside encoded alphabet");
        }
        ++actual_counts[value];
    }
    if (expected_counts != actual_counts) {
        throw std::runtime_error("BWT did not preserve symbol frequencies");
    }
    ++checked_cases;
}

void check_reference(std::string_view text) {
    check(text, reference_bwt(text));
}

void exhaustive(std::string& text, std::size_t remaining) {
    check_reference(text);
    if (remaining == 0) {
        return;
    }
    for (char value : std::string_view("abc")) {
        text.push_back(value);
        exhaustive(text, remaining - 1);
        text.pop_back();
    }
}

// Inputs above the parallel threshold of build_bwt. The expected BWT is
// computed row by row from the same SA, so the parallel loop must reproduce
// the sequential definition exactly for every thread count.
void check_large(std::string_view text) {
    const auto sa = fm_index::build_suffix_array(text);
    std::vector<fm_index::BwtSymbol> expected(sa.size());
    for (std::size_t row = 0; row < sa.size(); ++row) {
        expected[row] = sa[row] == 0
            ? fm_index::bwt_sentinel
            : static_cast<fm_index::BwtSymbol>(static_cast<unsigned char>(text[sa[row] - 1]) + 1U);
    }
    check(text, expected);
}

void expect_invalid(std::string_view text, const std::vector<std::size_t>& sa) {
    try {
        (void)fm_index::build_bwt(text, sa);
    } catch (const std::invalid_argument&) {
        ++checked_cases;
        return;
    }
    throw std::runtime_error("Expected invalid_argument for malformed SA");
}

} // namespace

int main() {
    try {
        check("", {0});
        check("A", {66, 0});
        check("BANANA", {66, 79, 79, 67, 0, 66, 66}); // ANNB$AA
        check("banana", {98, 111, 111, 99, 0, 98, 98}); // annb$aa
        check("MUJOIFATA", {66, 85, 71, 74, 80, 86, 0, 75, 66, 78});
        check("AAAA", {66, 66, 66, 66, 0});
        check(std::string_view("\0", 1), {1, 0});
        check(std::string_view("\xff", 1), {256, 0});
        check_reference(std::string_view("\0\xff\x80\0\x7f\xff", 6));
        check_reference("$a$$"); // A literal '$' is an ordinary input byte.
        check_reference(u8"čšćđž banana č");
        check_reference("abababababa");

        std::string text;
        for (unsigned int value = 0; value < 256; ++value) {
            text.push_back(static_cast<char>(static_cast<unsigned char>(value)));
        }
        check_reference(text);
        std::reverse(text.begin(), text.end());
        check_reference(text);
        check_reference(text + text);

        text.clear();
        exhaustive(text, 7);
        std::mt19937 generator(20261105U);
        for (std::size_t trial = 0; trial < 1000; ++trial) {
            text.resize(generator() % 257U);
            const unsigned int alphabet = trial % 2 == 0 ? 4U : 256U;
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            check_reference(text);
        }

        text.assign(65536, 'x');
        std::vector<fm_index::BwtSymbol> repeated(text.size() + 1, 121);
        repeated.back() = 0;
        check(text, repeated);

        // Parallel path: random small and byte alphabets, and a repetitive text.
        text.resize(std::size_t{1} << 20);
        for (unsigned int alphabet : {4U, 256U}) {
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            check_large(text);
        }
        for (std::size_t i = 0; i < text.size(); ++i) text[i] = "ACGTGCTAGCTAACGTACGTTGCA\n"[i % 25];
        check_large(text);

        // An invalid position in the middle of a large SA must still be
        // reported as invalid_argument, not escape a parallel region.
        auto broken = fm_index::build_suffix_array(text);
        broken[broken.size() / 2] = text.size() + 1;
        expect_invalid(text, broken);

        expect_invalid("", {});
        expect_invalid("A", {0});
        expect_invalid("A", {1, 0, 0});
        expect_invalid("A", {1, 2});
        expect_invalid("A", {std::numeric_limits<std::size_t>::max(), 0});

        std::cout << "Passed " << checked_cases << " BWT cases\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
