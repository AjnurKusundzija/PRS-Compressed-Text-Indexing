#include "fm_index/fm_index.hpp"

#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::size_t checked_queries = 0;
std::size_t checked_errors = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template <typename Function>
void expect_invalid(Function function) {
    try {
        function();
    } catch (const std::invalid_argument&) {
        ++checked_errors;
        return;
    }
    throw std::runtime_error("Expected invalid_argument was not thrown");
}

std::vector<std::size_t> reference_positions(std::string_view text, std::string_view pattern) {
    std::vector<std::size_t> positions;
    if (pattern.size() <= text.size()) {
        for (std::size_t i = 0; i <= text.size() - pattern.size(); ++i) {
            if (text.substr(i, pattern.size()) == pattern) {
                positions.push_back(i);
            }
        }
    }
    return positions;
}

void check_query(const fm_index::FMIndex& index, std::string_view pattern,
                 const std::vector<std::size_t>& expected) {
    require(index.count(pattern) == expected.size(), "Wrong FMIndex count");
    require(index.locate(pattern) == expected, "Wrong FMIndex positions");
    ++checked_queries;
}

void check_index(std::string_view text, const std::vector<std::string>& patterns) {
    for (std::size_t spacing : {std::size_t{1}, std::size_t{3}, std::size_t{256}}) {
        const fm_index::FMIndex index(text, spacing);
        require(index.size() == text.size(), "Index size must exclude sentinel");
        require(index.checkpoint_spacing() == spacing, "Wrong checkpoint spacing");
        for (const auto& pattern : patterns) {
            check_query(index, pattern, reference_positions(text, pattern));
        }
        expect_invalid([&] { (void)index.count(""); });
        expect_invalid([&] { (void)index.locate(""); });
    }
}

fm_index::FMIndex build_from_local_text() {
    const std::string local = "MUJOIFATA";
    return fm_index::FMIndex(local);
}

} // namespace

int main() {
    try {
        const fm_index::FMIndex banana("BANANA");
        require(banana.checkpoint_spacing() == 256, "Wrong default spacing");
        check_query(banana, "ANA", {1, 3});
        check_query(banana, "BANANA", {0});
        check_query(banana, "A", {1, 3, 5});
        check_query(banana, "XYZ", {});
        check_query(banana, "ANA", {1, 3}); // Repeated query must not mutate index.

        const auto local_index = build_from_local_text();
        check_query(local_index, "ATA", {6});
        check_query(banana, "ANA", {1, 3}); // Separate indexes stay independent.

        const fm_index::FMIndex temporary_input(std::string("BANANA"));
        check_query(temporary_input, "ANA", {1, 3});
        std::string source = "BANANA";
        const fm_index::FMIndex owned(source, 3);
        source.assign(10000, 'x');
        check_query(owned, "ANA", {1, 3});
        check_query(owned, "x", {});

        // Only the selected view is indexed; surrounding bytes are not retained.
        const std::string padded = "xxBANANAyy";
        const fm_index::FMIndex view_index(std::string_view(padded).substr(2, 6));
        check_query(view_index, "ANA", {1, 3});
        check_query(view_index, "xx", {});

        check_index("", {"a", " ", std::string(1, '\0')});
        check_index("AAAAA", {"A", "AA", "AAA", "AAAAA", "AAAAAA", "a"});
        check_index("a a ", {" ", "a ", " a", "  "});
        check_index("$a$$", {"$", "$$", "$a$$", "$$$"});
        check_index(u8"čšćđž č", {u8"č", u8"šć", u8"đž", u8" č", u8"Č"});
        check_index(std::string_view("\0\xff\x80\0\xff", 5),
                    {std::string("\0", 1), std::string("\xff", 1), std::string("\0\xff", 2),
                     std::string("\xff\x80", 2), std::string("\xff\0", 2)});

        std::string bytes;
        std::vector<std::string> patterns;
        for (unsigned int value = 0; value < 256; ++value) {
            const char byte = static_cast<char>(static_cast<unsigned char>(value));
            bytes.push_back(byte);
            patterns.emplace_back(1, byte);
        }
        patterns.emplace_back("\xff\0", 2);
        check_index(bytes + bytes, patterns);

        std::mt19937 generator(20261110U);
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
                    patterns.push_back(text.substr(generator() % text.size(), 1U + generator() % 20U));
                }
            }
            check_index(text, patterns);
        }
        check_index(std::string(70000, 'x'), {"x", "xx", std::string(257, 'x'), "y"});
        expect_invalid([] { fm_index::FMIndex index("BANANA", 0); });
        expect_invalid([] { fm_index::FMIndex index("", 0); });

        std::cout << "Passed " << checked_queries << " FMIndex query pairs, " << checked_errors
                  << " error checks and input-ownership examples\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
