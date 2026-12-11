#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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

std::string random_text(std::size_t size, unsigned int alphabet, std::mt19937& generator) {
    std::string text(size, '\0');
    for (char& value : text) {
        value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
    }
    return text;
}

// Linear-time check for large inputs, where the quadratic oracle is too slow.
// A suffix array is correct iff it is a permutation and every adjacent pair is
// ordered: suffix a < suffix b iff text[a] < text[b], or the first characters
// are equal and the suffixes one position later are ordered, i.e.
// rank[a + 1] < rank[b + 1] (rank is the inverse of the checked array).
void validate(std::string_view text, const std::vector<std::size_t>& sa) {
    const std::size_t n = text.size() + 1;
    const std::string where = ", case " + std::to_string(checked_cases)
                              + ", input length " + std::to_string(text.size());
    if (sa.size() != n || sa[0] != text.size()) {
        throw std::runtime_error("Suffix array size or sentinel row is wrong" + where);
    }
    std::vector<std::size_t> rank(n, n);  // n marks an unseen position
    for (std::size_t row = 0; row < n; ++row) {
        if (sa[row] >= n || rank[sa[row]] != n) {
            throw std::runtime_error("Suffix array is not a permutation" + where);
        }
        rank[sa[row]] = row;
    }
    // Row 0 is the sentinel suffix; rows 1..n-1 start with a text character.
    for (std::size_t row = 1; row + 1 < n; ++row) {
        const std::size_t a = sa[row];
        const std::size_t b = sa[row + 1];
        const auto first_a = static_cast<unsigned char>(text[a]);
        const auto first_b = static_cast<unsigned char>(text[b]);
        if (first_a > first_b || (first_a == first_b && rank[a + 1] > rank[b + 1])) {
            throw std::runtime_error("Suffix array rows " + std::to_string(row)
                                     + " and " + std::to_string(row + 1) + " are out of order" + where);
        }
    }
}

void check_large(std::string_view text) {
    validate(text, fm_index::build_suffix_array(text));
    ++checked_cases;
}

// The validator itself must reject wrong arrays, otherwise it proves nothing.
void validator_rejects_wrong_arrays() {
    std::mt19937 generator(7U);
    const std::string text = random_text(1000, 4, generator);
    const auto correct = fm_index::build_suffix_array(text);
    validate(text, correct);

    auto swapped = correct;
    std::swap(swapped[500], swapped[501]);
    auto duplicated = correct;
    duplicated[500] = duplicated[501];
    for (const auto* wrong : {&swapped, &duplicated}) {
        bool rejected = false;
        try {
            validate(text, *wrong);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        if (!rejected) {
            throw std::runtime_error("Validator accepted a wrong suffix array");
        }
        ++checked_cases;
    }
}

// Inputs above the parallel threshold (2^16): the parallel code paths must give
// exactly the suffix array for every thread count.
void large_cases() {
    constexpr std::size_t threshold = std::size_t{1} << 16;
    // Not divisible by any team size used in tests, so blocks have unequal ends.
    constexpr std::size_t size = (std::size_t{1} << 20) + 7;
    std::mt19937 generator(20261206U);

    check_large(random_text(size, 2, generator));
    check_large(random_text(size, 4, generator));
    // Many distinct LMS substrings: the recursion gets a large alphabet.
    check_large(random_text(size, 256, generator));
    check_large(random_text(threshold - 1, 4, generator));
    check_large(random_text(threshold, 4, generator));
    check_large(random_text(threshold + 1, 256, generator));

    // Periodic text like the measurement input (period 25).
    std::string text;
    while (text.size() < size) {
        text += "ACGTGCTAGCTAACGTACGTTGCA\n";
    }
    check_large(text);

    // One run of equal characters (no LMS positions at all).
    check_large(std::string(size, 'a'));
    // Long runs separated by single characters.
    text.assign(size, 'b');
    for (std::size_t i = 0; i < size; i += 9973) {
        text[i] = 'a';
    }
    check_large(text);

    // First half without LMS positions, second half with many: some thread
    // blocks compact nothing, others a lot (uneven per-block counts).
    text = std::string(size / 2, 'a') + random_text(size - size / 2, 4, generator);
    check_large(text);
    text = random_text(size / 2, 4, generator) + std::string(size - size / 2, 'z');
    check_large(text);

    // Fibonacci word: highly repetitive, deep SA-IS recursion.
    std::string previous = "a";
    text = "ab";
    while (text.size() < size) {
        std::string next = text + previous;
        previous = std::move(text);
        text = std::move(next);
    }
    check_large(text);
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

        validator_rejects_wrong_arrays();
        large_cases();
        std::cout << "Passed " << checked_cases << " suffix array cases\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
