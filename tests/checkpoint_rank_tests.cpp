#include "fm_index/checkpoint_rank.hpp"
#include "fm_index/suffix_array.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::size_t checked_cases = 0;
std::size_t checked_queries = 0;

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
        ++checked_cases;
        return;
    }
    throw std::runtime_error("Expected exception was not thrown");
}

// Incremental direct counting is independent of checkpoints and their mapping.
// Compare every valid prefix and every encoded symbol, including absent ones.
void check_bwt(const std::vector<fm_index::BwtSymbol>& bwt, std::size_t block_size) {
    const fm_index::CheckpointRank index(bwt, block_size);
    require(index.size() == bwt.size(), "Wrong BWT length");
    require(index.block_size() == block_size, "Wrong block size");
    require(index.checkpoint_count() == bwt.size() / block_size + 1,
            "Wrong checkpoint count");

    std::array<std::size_t, fm_index::bwt_alphabet_size> counts{};
    for (std::size_t end = 0; end <= bwt.size(); ++end) {
        for (std::size_t symbol = 0; symbol < counts.size(); ++symbol) {
            const auto actual = index.rank(static_cast<fm_index::BwtSymbol>(symbol), end);
            if (actual != counts[symbol]) {
                throw std::runtime_error("Rank mismatch, block size " + std::to_string(block_size)
                    + ", symbol " + std::to_string(symbol) + ", end " + std::to_string(end));
            }
            ++checked_queries;
        }
        if (end < bwt.size()) {
            ++counts[bwt[end]];
        }
    }
    std::size_t present = 0;
    for (std::size_t count : counts) {
        if (count != 0) {
            ++present;
        }
    }
    require(index.alphabet_size() == present, "Absent symbols should not get columns");
    ++checked_cases;
}

void check_text(std::string_view text) {
    const auto sa = fm_index::build_suffix_array(text);
    const auto bwt = fm_index::build_bwt(text, sa);
    for (std::size_t block_size : {std::size_t{1}, std::size_t{3}, std::size_t{16}, std::size_t{256}}) {
        check_bwt(bwt, block_size);
    }
}

std::size_t direct_rank(
    const std::vector<fm_index::BwtSymbol>& bwt,
    fm_index::BwtSymbol symbol,
    std::size_t end) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < end; ++i) {
        count += bwt[i] == symbol;
    }
    return count;
}

// Exercise scalar-byte, 32-vector unroll, 255-vector batch, and final-tail
// boundaries through the public rank interface.
void check_unrolled_count_boundaries() {
    std::vector<fm_index::BwtSymbol> bwt(5000);
    for (std::size_t i = 0; i < bwt.size(); ++i) {
        bwt[i] = static_cast<fm_index::BwtSymbol>(i % 256 + 1);
    }
    bwt[4095] = fm_index::bwt_sentinel;

    const fm_index::CheckpointRank index(bwt, bwt.size() + 1);
    constexpr std::array<std::size_t, 25> ends = {
        0, 1, 15, 16, 17, 31, 32, 33, 495, 496, 497, 511,
        512, 513, 527, 528, 529, 4079, 4080, 4081, 4095, 4096, 4097, 4999, 5000};
    for (fm_index::BwtSymbol symbol : {fm_index::BwtSymbol{42}, fm_index::BwtSymbol{256}}) {
        for (std::size_t end : ends) {
            require(index.rank(symbol, end) == direct_rank(bwt, symbol, end),
                    "Rank mismatch at an unrolled count boundary");
            ++checked_queries;
        }
        const auto actual = index.rank_pair(symbol, 17, bwt.size());
        require(actual.first == direct_rank(bwt, symbol, 17) &&
                    actual.second == direct_rank(bwt, symbol, bwt.size()),
                "Rank pair mismatch across unrolled count boundaries");
        ++checked_queries;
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

} // namespace

int main() {
    try {
        const auto banana_bwt = fm_index::build_bwt("banana", fm_index::build_suffix_array("banana"));
        const fm_index::CheckpointRank banana(banana_bwt, 3);
        require(banana.rank(98, 0) == 0, "Empty prefix must have rank zero");
        require(banana.rank(98, 3) == 1, "Wrong checkpoint rank");
        require(banana.rank(98, 6) == 2, "Wrong checkpoint rank");
        require(banana.rank(98, 7) == 3, "Wrong final rank");
        require(banana.rank(0, 4) == 0 && banana.rank(0, 5) == 1, "Wrong sentinel boundary");
        require(banana.alphabet_size() == 4 && banana.checkpoint_count() == 3,
                "Wrong compact banana dimensions");
        ++checked_cases;

        check_text("");
        check_text("A");
        check_text("banana");
        check_text("MUJOIFATA");
        check_text("AAAA");
        check_text("abababababa");
        check_text("$a$$");
        check_text(u8"čšćđž banana č");
        check_text(std::string_view("\0\xff\x80\0\x7f\xff", 6));
        check_bwt(banana_bwt, 7); // Final prefix is exactly a block boundary.
        check_bwt(banana_bwt, 8); // Entire BWT is shorter than a block.
        check_bwt(banana_bwt, std::numeric_limits<std::size_t>::max());
        check_unrolled_count_boundaries();

        std::string text;
        exhaustive(text, 5);
        std::mt19937 generator(20261107U);
        for (std::size_t trial = 0; trial < 100; ++trial) {
            text.resize(generator() % 66U);
            const unsigned int alphabet = trial % 2 == 0 ? 4U : 256U;
            for (char& value : text) {
                value = static_cast<char>(static_cast<unsigned char>(generator() % alphabet));
            }
            check_text(text);
        }
        text.clear();
        for (unsigned int value = 0; value < 256; ++value) {
            text.push_back(static_cast<char>(static_cast<unsigned char>(value)));
        }
        check_text(text); // All 257 encoded symbols, including symbol 256.

        text.assign(70000, 'x');
        auto large_bwt = fm_index::build_bwt(text, fm_index::build_suffix_array(text));
        const fm_index::CheckpointRank large(std::move(large_bwt));
        require(large.block_size() == 256, "Wrong default block size");
        require(large.alphabet_size() == 2, "Large repeated text needs only two columns");
        for (std::size_t end : {std::size_t{0}, std::size_t{1}, std::size_t{255}, std::size_t{256},
                                std::size_t{257}, std::size_t{65536}, std::size_t{70000}, std::size_t{70001}}) {
            require(large.rank(121, end) == (end <= 70000 ? end : 70000), "Large rank overflow");
            require(large.rank(0, end) == (end == 70001 ? 1U : 0U), "Large sentinel rank");
        }
        ++checked_cases;

        // Passing an lvalue owns a copy, so later input changes cannot affect rank.
        auto source = banana_bwt;
        const fm_index::CheckpointRank owned(source, 3);
        source.clear();
        require(owned.rank(98, 7) == 3, "Rank must own its BWT");
        ++checked_cases;

        expect_exception<std::invalid_argument>([] { fm_index::CheckpointRank index({0}, 0); });
        expect_exception<std::invalid_argument>([] { fm_index::CheckpointRank index({}); });
        expect_exception<std::invalid_argument>([] { fm_index::CheckpointRank index({1}); });
        expect_exception<std::invalid_argument>([] { fm_index::CheckpointRank index({0, 0}); });
        expect_exception<std::invalid_argument>([] { fm_index::CheckpointRank index({0, 257}); });
        expect_exception<std::invalid_argument>([] {
            fm_index::CheckpointRank index({0, std::numeric_limits<fm_index::BwtSymbol>::max()});
        });
        expect_exception<std::out_of_range>([&] { (void)banana.rank(257, 0); });
        expect_exception<std::out_of_range>([&] { (void)banana.rank(98, 8); });
        // An absent symbol must not bypass prefix boundary validation.
        expect_exception<std::out_of_range>([&] { (void)banana.rank(256, 8); });

        std::cout << "Passed " << checked_cases << " checkpoint rank cases, "
                  << checked_queries << " differential queries\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
