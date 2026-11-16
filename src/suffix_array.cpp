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
// values are in [0, upper]. I is the index type: std::int32_t for texts that
// fit in 32 bits (less memory traffic), std::int64_t for larger texts.
// Returns the suffix array of s[0..n) without a sentinel; a virtual sentinel
// smaller than every symbol is assumed.
// ---------------------------------------------------------------------------
template <class T, class I>
std::vector<I> sa_naive(const T* s, I n) {
    std::vector<I> sa(static_cast<std::size_t>(n));
    std::iota(sa.begin(), sa.end(), I{0});
    std::sort(sa.begin(), sa.end(), [&](I l, I r) {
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

template <class T, class I>
std::vector<I> sa_is(const T* s, I n, I upper) {
    if (n == 0) return {};
    if (n == 1) return {0};
    if (n == 2) return s[0] < s[1] ? std::vector<I>{0, 1} : std::vector<I>{1, 0};
    if (n < 10) return sa_naive<T, I>(s, n);

    std::vector<I> sa(static_cast<std::size_t>(n));
    std::vector<std::uint8_t> ls(static_cast<std::size_t>(n), 0);  // 1 = S-type
    for (I i = n - 2; i >= 0; --i) {
        ls[i] = s[i] == s[i + 1] ? ls[i + 1] : static_cast<std::uint8_t>(s[i] < s[i + 1]);
    }
    std::vector<I> sum_l(static_cast<std::size_t>(upper) + 1, 0);
    std::vector<I> sum_s(static_cast<std::size_t>(upper) + 1, 0);
    for (I i = 0; i < n; ++i) {
        if (!ls[i]) ++sum_s[s[i]];
        else ++sum_l[s[i] + 1];
    }
    for (I i = 0; i <= upper; ++i) {
        sum_s[i] += sum_l[i];
        if (i < upper) sum_l[i + 1] += sum_s[i];
    }

    std::vector<I> buf(static_cast<std::size_t>(upper) + 1);
    const auto induce = [&](const std::vector<I>& lms) {
        std::fill(sa.begin(), sa.end(), I{-1});
        std::copy(sum_s.begin(), sum_s.end(), buf.begin());
        for (I d : lms) {
            if (d == n) continue;
            sa[buf[s[d]]++] = d;
        }
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        sa[buf[s[n - 1]]++] = n - 1;
        for (I i = 0; i < n; ++i) {
            const I v = sa[i];
            if (v >= 1 && !ls[v - 1]) sa[buf[s[v - 1]]++] = v - 1;
        }
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        for (I i = n - 1; i >= 0; --i) {
            const I v = sa[i];
            if (v >= 1 && ls[v - 1]) sa[--buf[s[v - 1] + 1]] = v - 1;
        }
    };

    std::vector<I> lms_map(static_cast<std::size_t>(n) + 1, -1);
    I m = 0;
    for (I i = 1; i < n; ++i) {
        if (!ls[i - 1] && ls[i]) lms_map[i] = m++;
    }
    std::vector<I> lms;
    lms.reserve(static_cast<std::size_t>(m));
    for (I i = 1; i < n; ++i) {
        if (!ls[i - 1] && ls[i]) lms.push_back(i);
    }

    induce(lms);

    if (m) {
        std::vector<I> sorted_lms;
        sorted_lms.reserve(static_cast<std::size_t>(m));
        for (I v : sa) {
            if (lms_map[v] != -1) sorted_lms.push_back(v);
        }
        std::vector<I> rec_s(static_cast<std::size_t>(m));
        I rec_upper = 0;
        rec_s[lms_map[sorted_lms[0]]] = 0;
        for (I i = 1; i < m; ++i) {
            I l = sorted_lms[i - 1], r = sorted_lms[i];
            const I end_l = lms_map[l] + 1 < m ? lms[lms_map[l] + 1] : n;
            const I end_r = lms_map[r] + 1 < m ? lms[lms_map[r] + 1] : n;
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
        const auto rec_sa = sa_is<I, I>(rec_s.data(), m, rec_upper);
        for (I i = 0; i < m; ++i) sorted_lms[i] = lms[rec_sa[i]];
        induce(sorted_lms);
    }
    return sa;
}

// Texts shorter than this (text + sentinel must fit in int32) use 32-bit
// indices; longer texts use the same algorithm with 64-bit indices.
constexpr std::size_t kMaxText32 =
    static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) - 2;

// Suffix array of the text with the sentinel suffix placed first. The sentinel
// is the unique smallest symbol, so the remaining order equals the suffix
// array of the text alone.
template <class I>
std::vector<std::size_t> build_with_index(std::string_view text) {
    const auto sa = sa_is<unsigned char, I>(reinterpret_cast<const unsigned char*>(text.data()),
                                            static_cast<I>(text.size()), I{255});
    // Allocate the wide result only after SA-IS has released its working arrays.
    std::vector<std::size_t> result(text.size() + 1);
    result[0] = text.size();
    for (std::size_t i = 0; i < sa.size(); ++i) result[i + 1] = static_cast<std::size_t>(sa[i]);
    return result;
}

} // namespace

std::vector<std::size_t> build_suffix_array(std::string_view text) {
    if (text.size() >= static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max() - 1)) {
        throw std::length_error("Text is too large to append a sentinel");
    }
    if (text.empty()) return std::vector<std::size_t>{0};
    if (text.size() < kMaxText32) return build_with_index<std::int32_t>(text);
    return build_with_index<std::int64_t>(text);
}

} // namespace fm_index
