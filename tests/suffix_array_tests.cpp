#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::size_t checked_cases = 0;

// Intentionally simple, independent oracle for small inputs only.
std::vector<std::size_t> reference_suffix_array(std::string_view text) {
    std::vector<std::size_t> result(text.size() + 1);
    std::iota(result.begin(), result.end(), std::size_t{0});
    std::sort(result.begin(), result.end(), [text](std::size_t left, std::size_t right) {
        const auto a = text.substr(left);
        const auto b = text.substr(right);
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
            [](char x, char y) {
                return static_cast<unsigned char>(x) < static_cast<unsigned char>(y);
            });
    });
    return result;
}

void check(std::string_view text, const std::vector<std::size_t>& expected) {
    if (fm_index::build_suffix_array(text) != expected) {
        throw std::runtime_error("Suffix array mismatch, case " + std::to_string(checked_cases)
                                 + ", input length " + std::to_string(text.size()));
    }
    ++checked_cases;
}

void check_reference(std::string_view text) {
    check(text, reference_suffix_array(text));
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

} // namespace

int main() {
    try {
        check("", {0});
        check("A", {1, 0});
        check("BANANA", {6, 5, 3, 1, 0, 4, 2});
        check("MUJOIFATA", {9, 8, 6, 5, 4, 2, 0, 3, 7, 1});
        check("AAAA", {4, 3, 2, 1, 0});
        check_reference("abababababa");
        check_reference("mississippi");
        check_reference(std::string_view("\0\xff\x80\0\x7f\xff", 6));

        std::string bytes;
        for (unsigned int value = 0; value < 256; ++value) {
            bytes.push_back(static_cast<char>(static_cast<unsigned char>(value)));
        }
        check_reference(bytes);
        std::reverse(bytes.begin(), bytes.end());
        check_reference(bytes);
        check_reference(bytes + bytes);

        std::string text;
        exhaustive(text, 7);
        std::mt19937 generator(20261104U);
        for (std::size_t trial = 0; trial < 1000; ++trial) {
            const std::size_t length = generator() % 257U;
            text.resize(length);
            const unsigned int alphabet = trial % 2 == 0 ? 4U : 256U;
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            check_reference(text);
        }

        // Exercise many doubling rounds without the quadratic reference oracle.
        text.assign(65536, 'x');
        std::vector<std::size_t> expected(text.size() + 1);
        for (std::size_t i = 0; i < expected.size(); ++i) {
            expected[i] = text.size() - i;
        }
        check(text, expected);
        std::cout << "Passed " << checked_cases << " suffix array cases\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
