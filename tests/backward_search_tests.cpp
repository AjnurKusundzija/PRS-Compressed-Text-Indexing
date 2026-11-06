#include "fm_index/backward_search.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::size_t checked_indexes = 0;
std::size_t checked_queries = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

// Independent oracle: directly compare every possible starting position.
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

void check_query(
    std::string_view text,
    const std::vector<std::size_t>& sa,
    const fm_index::CTable& c,
    const fm_index::CheckpointRank& occ,
    std::string_view pattern) {
    const auto expected = reference_positions(text, pattern);
    const auto interval = fm_index::backward_search(pattern, c, occ);
    require(interval.begin <= interval.end && interval.end <= sa.size(), "Invalid SA interval");
    require(interval.size() == expected.size(), "Wrong number of occurrences");
    require(interval.empty() == expected.empty(), "Wrong empty interval state");
    if (expected.empty()) {
        require(interval.begin == 0 && interval.end == 0, "Missing pattern must return {0,0}");
    }

    // Read returned SA rows to verify exactly which suffixes the interval covers.
    // This is test validation, not a production locate implementation.
    std::vector<std::size_t> actual;
    for (std::size_t row = interval.begin; row < interval.end; ++row) {
        actual.push_back(sa[row]);
    }
    std::sort(actual.begin(), actual.end());
    require(actual == expected, "Wrong matching suffixes");
    ++checked_queries;
}

void check_index(std::string_view text, const std::vector<std::string>& patterns) {
    const auto sa = fm_index::build_suffix_array(text);
    const auto bwt = fm_index::build_bwt(text, sa);
    const auto c = fm_index::build_c_table(bwt);
    for (std::size_t spacing : {std::size_t{1}, std::size_t{3}, std::size_t{256}}) {
        const fm_index::CheckpointRank occ(bwt, spacing);
        for (const auto& pattern : patterns) {
            check_query(text, sa, c, occ, pattern);
        }
        bool rejected_empty = false;
        try {
            (void)fm_index::backward_search("", c, occ);
        } catch (const std::invalid_argument&) {
            rejected_empty = true;
        }
        require(rejected_empty, "Empty pattern must be rejected, even for empty text");
        ++checked_queries;
        ++checked_indexes;
    }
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

} // namespace

int main() {
    try {
        const auto sa = fm_index::build_suffix_array("BANANA");
        auto bwt = fm_index::build_bwt("BANANA", sa);
        const auto c = fm_index::build_c_table(bwt);
        const fm_index::CheckpointRank occ(std::move(bwt), 3);
        const auto ana = fm_index::backward_search("ANA", c, occ);
        require(ana.begin == 2 && ana.end == 4 && ana.size() == 2, "Known ANA interval mismatch");
        const auto entire = fm_index::backward_search("BANANA", c, occ);
        require(entire.begin == 4 && entire.end == 5, "Known entire-text interval mismatch");

        check_index("BANANA", {"ANA", "A", "N", "BANANA", "BANANAS", "XYZ", "NA", "AN", "BA", "BANA"});
        check_index("MUJOIFATA", {"ATA", "MUJOIFATA", "A", "TA", "FAT", "MUJO", "ZZ"});
        check_index("AAAAA", {"A", "AA", "AAA", "AAAA", "AAAAA", "AAAAAA", "B"});
        check_index("abababababa", {"a", "ab", "aba", "baba", "abababa", "ba", "bb"});
        check_index("", {"a", " ", "$", std::string(1, '\0')});
        check_index(" ", {" ", "  ", "a"});
        check_index("$a$$", {"$", "$$", "$a", "$a$$", "$$$"});
        check_index(u8"čšćđž č", {u8"č", u8"šć", u8"đž", u8" č", u8"Č", u8"žž"});
        check_index(std::string_view("\0\xff\x80\0\xff", 5),
                    {std::string("\0", 1), std::string("\xff", 1), std::string("\0\xff", 2),
                     std::string("\xff\x80", 2), std::string("\xff\0", 2)});

        std::string current;
        std::vector<std::string> texts;
        std::vector<std::string> patterns;
        generate_strings(current, 6, texts);
        generate_strings(current, 4, patterns);
        patterns.erase(patterns.begin()); // Empty pattern is checked separately.
        patterns.push_back("c");
        patterns.push_back("abababa");
        for (const auto& text : texts) {
            check_index(text, patterns);
        }

        std::mt19937 generator(20261108U);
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
        patterns.push_back(std::string("\xff\0", 2));
        check_index(bytes + bytes, patterns);
        check_index(std::string(70000, 'x'), {"x", "xx", std::string(257, 'x'), "y"});

        std::cout << "Passed " << checked_queries << " backward search queries over "
                  << checked_indexes << " rank indexes\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
