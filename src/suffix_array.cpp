#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace fm_index {
namespace {

// ---------------------------------------------------------------------------
// SA-IS (induced sorting), O(n) time. Works on any character type T whose
// values are in [0, upper]. Returns the suffix array of s[0..n) without a
// sentinel; a virtual sentinel smaller than every symbol is assumed.
// ---------------------------------------------------------------------------
template <class T>
std::vector<std::int32_t> sa_naive(const T* s, std::int32_t n) {
    std::vector<std::int32_t> sa(static_cast<std::size_t>(n));
    std::iota(sa.begin(), sa.end(), 0);
    std::sort(sa.begin(), sa.end(), [&](std::int32_t l, std::int32_t r) {
        if (l == r) return false;
        while (l < n && r < n) {
            if (s[l] != s[r]) return s[l] < s[r];
            ++l;
            ++r;
        }
        return l == n;
    });
    return sa;
}

template <class T>
std::vector<std::int32_t> sa_is(const T* s, std::int32_t n, std::int32_t upper) {
    if (n == 0) return {};
    if (n == 1) return {0};
    if (n == 2) return s[0] < s[1] ? std::vector<std::int32_t>{0, 1}
                                   : std::vector<std::int32_t>{1, 0};
    if (n < 10) return sa_naive(s, n);

    std::vector<std::int32_t> sa(static_cast<std::size_t>(n));
    std::vector<std::uint8_t> ls(static_cast<std::size_t>(n), 0);  // 1 = S-type
    for (std::int32_t i = n - 2; i >= 0; --i) {
        ls[i] = s[i] == s[i + 1] ? ls[i + 1] : static_cast<std::uint8_t>(s[i] < s[i + 1]);
    }
    std::vector<std::int32_t> sum_l(static_cast<std::size_t>(upper) + 1, 0);
    std::vector<std::int32_t> sum_s(static_cast<std::size_t>(upper) + 1, 0);
    for (std::int32_t i = 0; i < n; ++i) {
        if (!ls[i]) ++sum_s[s[i]];
        else ++sum_l[s[i] + 1];
    }
    for (std::int32_t i = 0; i <= upper; ++i) {
        sum_s[i] += sum_l[i];
        if (i < upper) sum_l[i + 1] += sum_s[i];
    }

    std::vector<std::int32_t> buf(static_cast<std::size_t>(upper) + 1);
    const auto induce = [&](const std::vector<std::int32_t>& lms) {
        std::fill(sa.begin(), sa.end(), -1);
        std::copy(sum_s.begin(), sum_s.end(), buf.begin());
        for (std::int32_t d : lms) {
            if (d == n) continue;
            sa[buf[s[d]]++] = d;
        }
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        sa[buf[s[n - 1]]++] = n - 1;
        for (std::int32_t i = 0; i < n; ++i) {
            const std::int32_t v = sa[i];
            if (v >= 1 && !ls[v - 1]) sa[buf[s[v - 1]]++] = v - 1;
        }
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        for (std::int32_t i = n - 1; i >= 0; --i) {
            const std::int32_t v = sa[i];
            if (v >= 1 && ls[v - 1]) sa[--buf[s[v - 1] + 1]] = v - 1;
        }
    };

    std::vector<std::int32_t> lms_map(static_cast<std::size_t>(n) + 1, -1);
    std::int32_t m = 0;
    for (std::int32_t i = 1; i < n; ++i) {
        if (!ls[i - 1] && ls[i]) lms_map[i] = m++;
    }
    std::vector<std::int32_t> lms;
    lms.reserve(static_cast<std::size_t>(m));
    for (std::int32_t i = 1; i < n; ++i) {
        if (!ls[i - 1] && ls[i]) lms.push_back(i);
    }

    induce(lms);

    if (m) {
        std::vector<std::int32_t> sorted_lms;
        sorted_lms.reserve(static_cast<std::size_t>(m));
        for (std::int32_t v : sa) {
            if (lms_map[v] != -1) sorted_lms.push_back(v);
        }
        std::vector<std::int32_t> rec_s(static_cast<std::size_t>(m));
        std::int32_t rec_upper = 0;
        rec_s[lms_map[sorted_lms[0]]] = 0;
        for (std::int32_t i = 1; i < m; ++i) {
            std::int32_t l = sorted_lms[i - 1], r = sorted_lms[i];
            const std::int32_t end_l = lms_map[l] + 1 < m ? lms[lms_map[l] + 1] : n;
            const std::int32_t end_r = lms_map[r] + 1 < m ? lms[lms_map[r] + 1] : n;
            bool same = true;
            if (end_l - l != end_r - r) {
                same = false;
            } else {
                while (l < end_l) {
                    if (s[l] != s[r]) break;
                    ++l;
                    ++r;
                }
                if (l == n || s[l] != s[r]) same = false;
            }
            if (!same) ++rec_upper;
            rec_s[lms_map[sorted_lms[i]]] = rec_upper;
        }
        const auto rec_sa = sa_is(rec_s.data(), m, rec_upper);
        for (std::int32_t i = 0; i < m; ++i) sorted_lms[i] = lms[rec_sa[i]];
        induce(sorted_lms);
    }
    return sa;
}

// ---------------------------------------------------------------------------
// Prefix doubling: kept only as a fallback for texts too large for 32-bit
// indices, and as a reference implementation in tests.
// ---------------------------------------------------------------------------
std::vector<std::size_t> build_suffix_array_doubling(std::string_view text) {
    const std::size_t n = text.size() + 1;
    constexpr std::size_t alphabet_size = 257;
    std::vector<std::size_t> suffix_array(n);
    std::vector<std::size_t> counts(std::max(n, alphabet_size), 0);
    const auto symbol = [text](std::size_t position) -> std::size_t {
        return position == text.size()
            ? 0
            : static_cast<std::size_t>(static_cast<unsigned char>(text[position])) + 1;
    };
    for (std::size_t i = 0; i < n; ++i) ++counts[symbol(i)];
    for (std::size_t i = 1; i < alphabet_size; ++i) counts[i] += counts[i - 1];
    for (std::size_t i = n; i > 0; --i) suffix_array[--counts[symbol(i - 1)]] = i - 1;

    std::vector<std::size_t> ranks(n);
    std::size_t classes = 1;
    ranks[suffix_array[0]] = 0;
    for (std::size_t i = 1; i < n; ++i) {
        if (symbol(suffix_array[i]) != symbol(suffix_array[i - 1])) ++classes;
        ranks[suffix_array[i]] = classes - 1;
    }
    if (classes == n) return suffix_array;

    std::vector<std::size_t> shifted(n);
    std::vector<std::size_t> next_ranks(n);
    for (std::size_t span = 1; span < n && classes < n;) {
        std::fill_n(counts.begin(), classes, std::size_t{0});
        for (std::size_t i = 0; i < n; ++i) {
            const std::size_t position = suffix_array[i];
            shifted[i] = position >= span ? position - span : n - (span - position);
            ++counts[ranks[shifted[i]]];
        }
        for (std::size_t i = 1; i < classes; ++i) counts[i] += counts[i - 1];
        for (std::size_t i = n; i > 0; --i) {
            const std::size_t position = shifted[i - 1];
            suffix_array[--counts[ranks[position]]] = position;
        }
        const auto second_rank = [&](std::size_t position) {
            return ranks[position >= n - span ? position - (n - span) : position + span];
        };
        std::size_t next_classes = 1;
        std::size_t previous = suffix_array[0];
        next_ranks[previous] = 0;
        std::size_t previous_first_rank = ranks[previous];
        std::size_t previous_second_rank = second_rank(previous);
        for (std::size_t i = 1; i < n; ++i) {
            const std::size_t current = suffix_array[i];
            const std::size_t current_first_rank = ranks[current];
            const std::size_t current_second_rank = second_rank(current);
            if (current_first_rank != previous_first_rank ||
                current_second_rank != previous_second_rank) {
                ++next_classes;
            }
            next_ranks[current] = next_classes - 1;
            previous_first_rank = current_first_rank;
            previous_second_rank = current_second_rank;
        }
        ranks.swap(next_ranks);
        classes = next_classes;
        if (span >= n - span) break;
        span *= 2;
    }
    return suffix_array;
}

} // namespace

std::vector<std::size_t> build_suffix_array(std::string_view text) {
    if (text.size() == std::numeric_limits<std::size_t>::max()) {
        throw std::length_error("Text is too large to append a sentinel");
    }
    // 32-bit indices need n (text + sentinel) to fit in int32.
    if (text.size() >= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max() - 1)) {
        return build_suffix_array_doubling(text);
    }
    const std::size_t n = text.size() + 1;
    std::vector<std::size_t> result(n);
    // The sentinel is the unique smallest symbol, so its suffix comes first and
    // the remaining order equals the suffix array of the text alone.
    result[0] = text.size();
    if (text.empty()) return result;

    const auto sa = sa_is(reinterpret_cast<const unsigned char*>(text.data()),
                          static_cast<std::int32_t>(text.size()), 255);
    for (std::size_t i = 0; i < sa.size(); ++i) result[i + 1] = static_cast<std::size_t>(sa[i]);
    return result;
}

} // namespace fm_index