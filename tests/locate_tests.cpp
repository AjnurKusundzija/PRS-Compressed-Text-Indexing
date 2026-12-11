#include "fm_index/locate.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <numeric>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::size_t checked_queries = 0;
std::size_t checked_invalid = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Exception, typename Function>
void expect_exception(Function function) {
    try {
        function();
    } catch (const Exception&) {
        ++checked_invalid;
        return;
    }
    throw std::runtime_error("Expected exception was not thrown");
}

std::vector<std::size_t> reference_positions(std::string_view text, std::string_view pattern) {
    std::vector<std::size_t> result;
    if (pattern.size() <= text.size()) {
        for (std::size_t position = 0; position <= text.size() - pattern.size(); ++position) {
            if (text.substr(position, pattern.size()) == pattern) {
                result.push_back(position);
            }
        }
    }
    return result;
}

void check_index(std::string_view text, const std::vector<std::string>& patterns) {
    const auto sa = fm_index::build_suffix_array(text);
    const auto original_sa = sa;
    auto bwt = fm_index::build_bwt(text, sa);
    const auto c = fm_index::build_c_table(bwt);
    const fm_index::CheckpointRank occ(std::move(bwt), 3);
    for (const auto& pattern : patterns) {
        const auto matches = fm_index::backward_search(pattern, c, occ);
        const auto positions = fm_index::locate(sa, matches);
        require(positions == reference_positions(text, pattern), "Locate mismatch");
        require(positions.size() == matches.size(), "Count and locate disagree");
        ++checked_queries;
    }
    require(sa == original_sa, "Locate must not modify the suffix array");
}

void generate_strings(std::string& current, std::size_t remaining, std::vector<std::string>& output) {
    output.push_back(current);
    if (remaining == 0) {
        return;
    }
    for (char value : std::string_view("ab")) {
        current.push_back(value);
        generate_strings(current, remaining - 1, output);
        current.pop_back();
    }
}

// Large intervals (above the parallel threshold) are checked against a plain
// std::sort of the selected SA rows. locate() only validates the selected rows,
// so the "suffix array" can be any permutation of 0..text_size with the
// sentinel position text_size somewhere; this is fast and gives full control.
void check_large(const std::vector<std::size_t>& sa, fm_index::SearchInterval interval) {
    auto expected = std::vector<std::size_t>(
        sa.begin() + static_cast<std::ptrdiff_t>(interval.begin),
        sa.begin() + static_cast<std::ptrdiff_t>(interval.end));
    std::sort(expected.begin(), expected.end());
    const auto original = sa;
    require(fm_index::locate(sa, interval) == expected, "Large locate mismatch");
    require(sa == original, "Locate must not modify the suffix array");
    ++checked_queries;
}

void large_cases() {
    constexpr std::size_t threshold = std::size_t{1} << 16;
    // Not divisible by any team size used in tests; larger than several task cutoffs.
    constexpr std::size_t text_size = (std::size_t{1} << 20) + 6;
    std::mt19937_64 generator(20261206U);

    // Random order, sentinel row first (as in a genuine SA).
    std::vector<std::size_t> sa(text_size + 1);
    std::iota(sa.begin() + 1, sa.end(), std::size_t{0});
    sa[0] = text_size;
    std::shuffle(sa.begin() + 1, sa.end(), generator);

    check_large(sa, {1, text_size + 1});                       // everything
    check_large(sa, {1, 1 + threshold});                       // exactly the threshold
    check_large(sa, {1, threshold});                           // just below
    check_large(sa, {1, 2 + threshold});                       // just above
    check_large(sa, {12345, 12345 + 3 * threshold + 17});      // interior, odd length
    check_large(sa, {text_size - 100000, text_size + 1});      // up to the last row
    check_large(sa, {5, 5});                                   // empty
    check_large(sa, {1, 2});                                   // one match

    // Already sorted and reverse sorted (typical for repetitive texts).
    std::iota(sa.begin() + 1, sa.end(), std::size_t{0});
    check_large(sa, {1, text_size + 1});
    std::reverse(sa.begin() + 1, sa.end());
    check_large(sa, {1, text_size + 1});

    // Many equal elements: the merge must not depend on strict ordering.
    std::vector<std::size_t> equal(3 * threshold + 1, 7);
    equal[0] = 200;                                            // sentinel row (text_size = 200)
    check_large(equal, {1, equal.size()});

    // A sentinel (or out-of-text) row in the selected interval must raise the
    // error from the parallel branch, whichever thread's block contains it.
    std::iota(sa.begin() + 1, sa.end(), std::size_t{0});
    for (std::size_t row : {std::size_t{1}, text_size / 2, text_size}) {
        auto broken = sa;
        broken[row] = text_size;
        expect_exception<std::invalid_argument>([&] {
            (void)fm_index::locate(broken, {1, text_size + 1});
        });
        broken[row] = std::numeric_limits<std::size_t>::max();
        expect_exception<std::invalid_argument>([&] {
            (void)fm_index::locate(broken, {1, text_size + 1});
        });
    }
}

} // namespace

int main() {
    try {
        const std::vector<std::size_t> banana_sa{6, 5, 3, 1, 0, 4, 2};
        require(fm_index::locate(banana_sa, {2, 4}) == std::vector<std::size_t>({1, 3}),
                "Known BANANA + ANA result must be [1,3]");
        require(fm_index::locate(banana_sa, {4, 5}) == std::vector<std::size_t>({0}),
                "A match at text position zero must be preserved");
        require(fm_index::locate(banana_sa, {0, 0}).empty(), "Canonical empty interval");
        require(fm_index::locate(banana_sa, {3, 3}).empty(), "Interior empty interval");
        require(fm_index::locate(banana_sa, {7, 7}).empty(), "End empty interval");
        require(fm_index::locate({0}, {0, 0}).empty(), "Empty source text");

        check_index("BANANA", {"ANA", "A", "BANANA", "NA", "N", "XYZ", "BANANAS"});
        const auto mujo_sa = fm_index::build_suffix_array("MUJOIFATA");
        require(fm_index::locate(mujo_sa, {2, 3}) == std::vector<std::size_t>({6}),
                "Known MUJOIFATA + ATA result must be [6]");
        check_index("MUJOIFATA", {"ATA", "A", "MUJOIFATA", "TA", "ZZ"});
        check_index("AAAAA", {"A", "AA", "AAA", "AAAAA", "AAAAAA"});
        check_index("abababababa", {"aba", "baba", "ab", "b", "bb"});
        check_index("", {"A", " ", std::string(1, '\0')});
        check_index("a a ", {" ", "a ", " a", "  "});
        check_index("$a$$", {"$", "$$", "$a$$", "$$$"});
        check_index(u8"čšćđž č", {u8"č", u8"šć", u8"đž", u8" č", u8"Č"});
        check_index(std::string_view("\0\xff\x80\0\xff", 5),
                    {std::string("\0", 1), std::string("\xff", 1), std::string("\0\xff", 2),
                     std::string("\xff\x80", 2), std::string("\xff\0", 2)});

        std::string current;
        std::vector<std::string> texts;
        std::vector<std::string> patterns;
        generate_strings(current, 6, texts);
        generate_strings(current, 4, patterns);
        patterns.erase(patterns.begin());
        patterns.push_back("c");
        patterns.push_back("abababa");
        for (const auto& text : texts) {
            check_index(text, patterns);
        }

        std::mt19937 generator(20261109U);
        for (std::size_t trial = 0; trial < 100; ++trial) {
            std::string text(generator() % 129U, '\0');
            const unsigned int alphabet = trial % 2 == 0 ? 4U : 256U;
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            patterns.clear();
            for (std::size_t sample = 0; sample < 20; ++sample) {
                std::string pattern(1U + generator() % 20U, '\0');
                for (char& value : pattern) {
                    value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
                }
                patterns.push_back(pattern);
                if (!text.empty()) {
                    const std::size_t start = generator() % text.size();
                    patterns.push_back(text.substr(start, 1U + generator() % 20U));
                }
            }
            check_index(text, patterns);
        }
        std::string bytes;
        patterns.clear();
        for (unsigned int value = 0; value < 256; ++value) {
            const char byte = static_cast<char>(static_cast<unsigned char>(value));
            bytes.push_back(byte);
            patterns.emplace_back(1, byte);
        }
        check_index(bytes + bytes, patterns);
        check_index(std::string(70000, 'x'), {"x", "xx", std::string(257, 'x'), "y"});

        large_cases();

        expect_exception<std::invalid_argument>([] { (void)fm_index::locate({}, {0, 0}); });
        expect_exception<std::invalid_argument>([&] { (void)fm_index::locate(banana_sa, {4, 2}); });
        expect_exception<std::out_of_range>([&] { (void)fm_index::locate(banana_sa, {0, 8}); });
        expect_exception<std::out_of_range>([&] { (void)fm_index::locate(banana_sa, {8, 8}); });
        expect_exception<std::out_of_range>([&] {
            (void)fm_index::locate(banana_sa, {0, std::numeric_limits<std::size_t>::max()});
        });
        expect_exception<std::invalid_argument>([&] { (void)fm_index::locate(banana_sa, {0, 1}); });
        expect_exception<std::invalid_argument>([] { (void)fm_index::locate({0}, {0, 1}); });
        expect_exception<std::invalid_argument>([] { (void)fm_index::locate({1, 42}, {1, 2}); });

        std::cout << "Passed " << checked_queries << " locate queries, " << checked_invalid
                  << " invalid-input checks and known interval examples\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
