#include "fm_index/checkpoint_rank.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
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

// Large BWTs (above the parallel threshold) are checked against a plain
// sequential prefix count. CheckpointRank does not require a genuine BWT, so the
// sequences are generated directly, which also allows any sentinel position.
std::vector<fm_index::BwtSymbol> make_sequence(std::size_t size, std::size_t sentinel_at,
                                               unsigned int alphabet, std::mt19937& generator) {
    std::vector<fm_index::BwtSymbol> bwt(size);
    for (auto& symbol : bwt) {
        symbol = static_cast<fm_index::BwtSymbol>(1U + generator() % alphabet);
    }
    bwt.at(sentinel_at) = fm_index::bwt_sentinel;
    return bwt;
}

// Every checkpoint boundary is checked for all 257 symbols (a rank at a block
// boundary reads the checkpoint row without scanning), plus the positions around
// the sentinel and random prefixes for random symbols.
void check_large(const std::vector<fm_index::BwtSymbol>& bwt, std::size_t block_size,
                 std::mt19937& generator) {
    const fm_index::CheckpointRank index(bwt, block_size);
    require(index.size() == bwt.size(), "Wrong large BWT length");
    require(index.checkpoint_count() == bwt.size() / block_size + 1, "Wrong large checkpoint count");

    std::vector<std::size_t> random_ends(2000);
    for (auto& end : random_ends) {
        end = generator() % (bwt.size() + 1);
    }
    std::size_t sentinel_at = 0;
    while (bwt[sentinel_at] != fm_index::bwt_sentinel) {
        ++sentinel_at;
    }
    random_ends.push_back(sentinel_at);
    random_ends.push_back(sentinel_at + 1);
    random_ends.push_back(bwt.size());
    std::sort(random_ends.begin(), random_ends.end());
    std::size_t next_random = 0;

    std::array<std::size_t, fm_index::bwt_alphabet_size> counts{};
    const auto check_all = [&](std::size_t end) {
        for (std::size_t symbol = 0; symbol < counts.size(); ++symbol) {
            if (index.rank(static_cast<fm_index::BwtSymbol>(symbol), end) != counts[symbol]) {
                throw std::runtime_error("Large rank mismatch, block size " + std::to_string(block_size)
                    + ", size " + std::to_string(bwt.size()) + ", symbol " + std::to_string(symbol)
                    + ", end " + std::to_string(end));
            }
            ++checked_queries;
        }
    };
    for (std::size_t end = 0; end <= bwt.size(); ++end) {
        if (end % block_size == 0) {
            check_all(end);
        } else {
            while (next_random < random_ends.size() && random_ends[next_random] < end) {
                ++next_random;
            }
            if (next_random < random_ends.size() && random_ends[next_random] == end) {
                check_all(end);
            }
        }
        if (end < bwt.size()) {
            ++counts[bwt[end]];
        }
    }
    ++checked_cases;
}

void large_cases() {
    constexpr std::size_t threshold = std::size_t{1} << 16;
    // Not divisible by any team size used in tests, so chunks have unequal ends.
    constexpr std::size_t size = (std::size_t{1} << 18) + 7;
    std::mt19937 generator(20261205U);

    // Block sizes: power of two, one that does not divide the size, a large prime
    // and one so large that there is no complete block at all.
    for (std::size_t block_size : {std::size_t{64}, std::size_t{256}, std::size_t{1000},
                                   std::size_t{4099}, std::size_t{1} << 20}) {
        // Sentinel in the first / a middle / the last chunk, and next to block borders.
        for (std::size_t sentinel_at : {std::size_t{0}, size / 3, size / 2, size - 1}) {
            check_large(make_sequence(size, sentinel_at, 4, generator), block_size, generator);
        }
        // All 256 byte values, so symbol 256 (the placeholder's symbol) is present.
        check_large(make_sequence(size, size / 2, 256, generator), block_size, generator);
        check_large(make_sequence(size, 0, 256, generator), block_size, generator);
        check_large(make_sequence(size, size - 1, 256, generator), block_size, generator);
    }

    // Sentinel exactly at a block boundary and one before it.
    for (std::size_t sentinel_at : {std::size_t{256 * 100}, std::size_t{256 * 100 - 1},
                                    std::size_t{256 * 100 + 1}}) {
        check_large(make_sequence(size, sentinel_at, 256, generator), 256, generator);
    }

    // Around the threshold.
    check_large(make_sequence(threshold, threshold / 2, 4, generator), 256, generator);
    check_large(make_sequence(threshold - 1, 5, 4, generator), 256, generator);
    check_large(make_sequence(threshold + 1, threshold, 256, generator), 256, generator);

    // Only the highest symbol (byte 255) besides the sentinel: its column is the
    // one the placeholder correction touches.
    std::vector<fm_index::BwtSymbol> bwt(size, 256);
    bwt[size / 2] = fm_index::bwt_sentinel;
    check_large(bwt, 256, generator);
    bwt[size / 2] = 256;
    bwt[0] = fm_index::bwt_sentinel;
    check_large(bwt, 100, generator);

    // Repetitive text: the same short period in every chunk.
    for (std::size_t i = 0; i < size; ++i) {
        bwt[i] = static_cast<fm_index::BwtSymbol>(1U + (i % 7U) * 3U);
    }
    bwt[123456] = fm_index::bwt_sentinel;
    check_large(bwt, 256, generator);

    // One symbol repeated, and a real BWT of a large repetitive text.
    std::fill(bwt.begin(), bwt.end(), static_cast<fm_index::BwtSymbol>(5));
    bwt[size - 1] = fm_index::bwt_sentinel;
    check_large(bwt, 256, generator);
    std::string text;
    while (text.size() < 200000) {
        text += "ACGTGCTAGCTAACGTACGTTGCA\n";
    }
    {
        const auto genuine = fm_index::build_bwt(text, fm_index::build_suffix_array(text));
        check_large(genuine, 256, generator);
        check_large(genuine, 1000, generator);
    }

    // Invalid inputs in the parallel branch: the exception must reach the caller,
    // whichever thread's chunk contains the error.
    for (std::size_t position : {std::size_t{0}, size / 2, size - 1}) {
        auto invalid = make_sequence(size, size / 3, 4, generator);
        invalid[position] = 257;
        expect_exception<std::invalid_argument>([&] { fm_index::CheckpointRank index(invalid); });
        invalid[position] = std::numeric_limits<fm_index::BwtSymbol>::max();
        expect_exception<std::invalid_argument>([&] { fm_index::CheckpointRank index(invalid); });
    }
    auto two_sentinels = make_sequence(size, 10, 4, generator);
    two_sentinels[size - 10] = fm_index::bwt_sentinel;
    expect_exception<std::invalid_argument>([&] { fm_index::CheckpointRank index(two_sentinels); });
    auto no_sentinel = make_sequence(size, 10, 4, generator);
    no_sentinel[10] = 1;
    expect_exception<std::invalid_argument>([&] { fm_index::CheckpointRank index(no_sentinel); });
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

        large_cases();

        std::cout << "Passed " << checked_cases << " checkpoint rank cases, "
                  << checked_queries << " differential queries\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
