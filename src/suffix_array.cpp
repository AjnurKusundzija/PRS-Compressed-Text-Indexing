#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace fm_index {

std::vector<std::size_t> build_suffix_array(std::string_view text, SortProgress progress) {
    if (text.size() == std::numeric_limits<std::size_t>::max()) {
        throw std::length_error("Text is too large to append a sentinel");
    }
    const std::size_t n = text.size() + 1;
    constexpr std::size_t alphabet_size = 257;
    std::vector<std::size_t> suffix_array(n);
    std::vector<std::size_t> counts(std::max(n, alphabet_size), 0);
    const auto symbol = [text](std::size_t position) -> std::size_t {
        return position == text.size()
            ? 0
            : static_cast<std::size_t>(static_cast<unsigned char>(text[position])) + 1;
    };

    for (std::size_t i = 0; i < n; ++i) {
        ++counts[symbol(i)];
    }
    for (std::size_t i = 1; i < alphabet_size; ++i) {
        counts[i] += counts[i - 1];
    }
    for (std::size_t i = n; i > 0; --i) {
        suffix_array[--counts[symbol(i - 1)]] = i - 1;
    }

    std::vector<std::size_t> ranks(n);
    std::size_t classes = 1;
    ranks[suffix_array[0]] = 0;
    for (std::size_t i = 1; i < n; ++i) {
        if (symbol(suffix_array[i]) != symbol(suffix_array[i - 1])) {
            ++classes;
        }
        ranks[suffix_array[i]] = classes - 1;
    }
    if (classes == n) {
        return suffix_array;
    }

    std::vector<std::size_t> shifted(n);
    std::vector<std::size_t> next_ranks(n);
    std::size_t maximum_rounds = 0;
    if (progress) {
        for (auto remaining = n - 1; remaining; remaining >>= 1) ++maximum_rounds;
    }
    std::size_t round = 0;
    for (std::size_t span = 1; span < n && classes < n;) {
        if (progress) progress(++round, maximum_rounds);
        // Shifting the sorted cyclic starts orders the second half of each pair.
        // A stable counting sort by the first rank then orders the full pair.
        std::fill_n(counts.begin(), classes, std::size_t{0});
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t position = suffix_array[i];
            shifted[i] = position >= span ? position - span : n - (span - position);
            ++counts[ranks[shifted[i]]];
        }
        for (std::size_t i = 1; i < classes; ++i) {
            counts[i] += counts[i - 1];
        }
        for (std::size_t i = n; i > 0; --i) {
            const std::size_t position = shifted[i - 1];
            suffix_array[--counts[ranks[position]]] = position;
        }

        // Conditional wrap avoids overflow from (position + span) % n.
        const auto second_rank = [&](std::size_t position) {
            return ranks[position >= n - span ? position - (n - span) : position + span];
        };
        std::size_t next_classes = 1;
        next_ranks[suffix_array[0]] = 0;
        for (std::size_t i = 1; i < n; ++i) {
            const std::size_t current = suffix_array[i];
            const std::size_t previous = suffix_array[i - 1];
            if (ranks[current] != ranks[previous] || second_rank(current) != second_rank(previous)) {
                ++next_classes;
            }
            next_ranks[current] = next_classes - 1;
        }
        ranks.swap(next_ranks);
        classes = next_classes;
        // Once 2 * span >= n, the unique sentinel distinguishes all rotations.
        if (span >= n - span) {
            break;
        }
        span *= 2;
    }
    // The minimum sentinel makes cyclic-rotation order equal to suffix order.
    return suffix_array;
}

} // namespace fm_index
