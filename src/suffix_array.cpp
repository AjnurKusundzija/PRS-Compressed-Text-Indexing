#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace fm_index {
namespace {

// Below this many elements, starting a parallel region costs more than the loop.
constexpr std::size_t kParallelThreshold = std::size_t{1} << 16;

// One counter per thread, aligned to a cache line to avoid false sharing.
struct alignas(64) ThreadCount {
    std::size_t value = 0;
};

// Returns, in order of appearance in sa, every v with lms_map[v] != -1 (the
// LMS positions); there are exactly m of them. sa is used as scratch space and
// is left overwritten: the caller no longer needs it.
//
// Order must be preserved, so this is a parallel compaction in two passes:
// each thread compacts the LMS positions of its block to the start of that
// block (the random lms_map access happens only here, once per element), a
// single thread turns the per-block counts into offsets (exclusive prefix
// sum), and each thread copies its compacted block to its offset.
template <class I>
std::vector<I> extract_sorted_lms(std::vector<I>& sa, const std::vector<I>& lms_map, I m) {
    std::vector<I> sorted_lms(static_cast<std::size_t>(m));
    const std::size_t n = sa.size();
    // Allocated before the region: bad_alloc must not be thrown inside it.
    std::size_t max_threads = 1;
#ifdef _OPENMP
    max_threads = static_cast<std::size_t>(omp_get_max_threads());
#endif
    std::vector<ThreadCount> counts(max_threads);

#pragma omp parallel default(none) shared(sa, lms_map, sorted_lms, counts) firstprivate(n) \
    if(n >= kParallelThreshold)
    {
        std::size_t threads = 1;
        std::size_t thread = 0;
#ifdef _OPENMP
        threads = static_cast<std::size_t>(omp_get_num_threads());
        thread = static_cast<std::size_t>(omp_get_thread_num());
#endif
        const std::size_t begin = n * thread / threads;
        const std::size_t end = n * (thread + 1) / threads;

        // Pass 1, in place: the write index never passes the read index, and
        // no thread touches another thread's block.
        std::size_t kept = begin;
        for (std::size_t i = begin; i < end; ++i) {
            const I v = sa[i];
            if (lms_map[static_cast<std::size_t>(v)] != -1) {
                sa[kept++] = v;
            }
        }
        const std::size_t found = kept - begin;
        counts[thread].value = found;

        // All counts must be written before they are summed.
#pragma omp barrier
        // The implicit barrier at the end of single is needed: pass 2 reads
        // the offsets.
#pragma omp single
        {
            std::size_t offset = 0;
            for (std::size_t t = 0; t < threads; ++t) {
                const std::size_t count = counts[t].value;
                counts[t].value = offset;
                offset += count;
            }
        }

        // Pass 2: sequential copy of the compacted block to its offset.
        std::copy(sa.data() + begin, sa.data() + begin + found,
                  sorted_lms.data() + counts[thread].value);
    }
    return sorted_lms;
}

// True if the LMS substrings starting at LMS positions l and r differ. A LMS
// substring runs from its LMS position up to and including the next one (or to
// the virtual sentinel at n). lms lists the LMS positions in text order and
// lms_map[v] is the index of v in lms. Same comparison as the original loop.
template <class T, class I>
bool lms_substrings_differ(const T* s, I n, const std::vector<I>& lms,
                           const std::vector<I>& lms_map, I m, I l, I r) {
    const I next_l = lms_map[static_cast<std::size_t>(l)] + 1;
    const I next_r = lms_map[static_cast<std::size_t>(r)] + 1;
    const I end_l = next_l < m ? lms[static_cast<std::size_t>(next_l)] : n;
    const I end_r = next_r < m ? lms[static_cast<std::size_t>(next_r)] : n;
    if (end_l - l != end_r - r) return true;
    while (l < end_l) {
        if (s[l] != s[r]) break;
        ++l;
        ++r;
    }
    return l == n || s[l] != s[r];
}

// Names the LMS substrings. sorted_lms holds the m LMS positions sorted by
// their LMS substrings, so equal substrings are adjacent. The name of
// sorted_lms[i] is the number of positions i' <= i whose substring differs
// from the previous one: an inclusive prefix sum of "differs" flags. Names are
// written in text order (rec_s[lms_map[v]]), giving the reduced string for the
// recursion; returns the largest name.
//
// Same scheme as extract_sorted_lms: pass 1 compares each pair (the random
// lms_map / lms reads happen only here) and counts the changes per block, a
// single thread turns the counts into each block's starting name, pass 2
// writes the names. Between the passes the target index and the flag of every
// i are kept in sa, which is free scratch space here (it is rebuilt by the
// final induce). Two LMS positions are never adjacent, so m <= n / 2 and
// sa[i] and sa[m + i] both fit.
template <class T, class I>
I name_lms_substrings(const T* s, I n, const std::vector<I>& lms, const std::vector<I>& lms_map,
                      const std::vector<I>& sorted_lms, std::vector<I>& rec_s, std::vector<I>& sa) {
    const I m = static_cast<I>(sorted_lms.size());
    const std::size_t pairs_end = sorted_lms.size();  // pairs (i - 1, i) for i in [1, m)
    std::size_t max_threads = 1;
#ifdef _OPENMP
    max_threads = static_cast<std::size_t>(omp_get_max_threads());
#endif
    std::vector<ThreadCount> counts(max_threads);
    std::size_t total_changes = 0;

#pragma omp parallel default(none) \
    shared(s, lms, lms_map, sorted_lms, rec_s, sa, counts, total_changes) \
    firstprivate(n, m, pairs_end) if(pairs_end >= kParallelThreshold)
    {
        std::size_t threads = 1;
        std::size_t thread = 0;
#ifdef _OPENMP
        threads = static_cast<std::size_t>(omp_get_num_threads());
        thread = static_cast<std::size_t>(omp_get_thread_num());
#endif
        // Static split of i in [1, m); element 0 always gets name 0.
        const std::size_t pairs = pairs_end - 1;
        const std::size_t begin = 1 + pairs * thread / threads;
        const std::size_t end = 1 + pairs * (thread + 1) / threads;
        const std::size_t flags = pairs_end;  // flags are stored in sa[m + i]

        // Pass 1: compare with the predecessor, remember where the name goes
        // and whether the substring changed.
        std::size_t changes = 0;
        for (std::size_t i = begin; i < end; ++i) {
            const I r = sorted_lms[i];
            const bool differs = lms_substrings_differ(s, n, lms, lms_map, m, sorted_lms[i - 1], r);
            sa[i] = lms_map[static_cast<std::size_t>(r)];
            sa[flags + i] = differs ? 1 : 0;
            changes += differs ? 1 : 0;
        }
        counts[thread].value = changes;

        // All counts must be written before they are summed.
#pragma omp barrier
        // Implicit barrier at the end of single: pass 2 reads the offsets.
#pragma omp single
        {
            std::size_t offset = 0;
            for (std::size_t t = 0; t < threads; ++t) {
                const std::size_t count = counts[t].value;
                counts[t].value = offset;
                offset += count;
            }
            total_changes = offset;
        }

        // Pass 2: the block starts with the number of changes before it.
        I name = static_cast<I>(counts[thread].value);
        for (std::size_t i = begin; i < end; ++i) {
            name += sa[flags + i];
            rec_s[static_cast<std::size_t>(sa[i])] = name;
        }
    }
    rec_s[static_cast<std::size_t>(lms_map[static_cast<std::size_t>(sorted_lms[0])])] = 0;
    return static_cast<I>(total_changes);
}

// Largest alphabet for which every thread gets its own bucket histogram. In the
// recursion the alphabet is the number of distinct LMS names, which can reach
// tens of millions on random text; private histograms of that size would cost
// more memory and time than the counting itself.
constexpr std::size_t kMaxParallelAlphabet = std::size_t{1} << 16;

// Bucket sizes for induced sorting: L-type characters are counted in
// sum_s[c], S-type characters in sum_l[c + 1] (the layout the prefix sums in
// sa_is expect). An S-type character is never the largest symbol, so c + 1
// stays in range.
//
// Same scheme as the C table: each thread counts its block into a private
// histogram, the histograms are merged sequentially. Here the histograms live
// in one shared vector (their size is only known at run time), one slice per
// thread, separated by a 16-element (64-byte) gap, so no cache line holds two
// threads' counters (no false sharing).
template <class T, class I>
void count_bucket_sizes(const T* s, const std::vector<std::uint8_t>& ls, I upper,
                        std::vector<I>& sum_l, std::vector<I>& sum_s) {
    const std::size_t n = ls.size();
    const std::size_t symbols = static_cast<std::size_t>(upper) + 1;
    std::size_t max_threads = 1;
#ifdef _OPENMP
    max_threads = static_cast<std::size_t>(omp_get_max_threads());
#endif
    if (max_threads == 1 || n < kParallelThreshold || symbols > kMaxParallelAlphabet) {
        for (std::size_t i = 0; i < n; ++i) {
            const auto c = static_cast<std::size_t>(s[i]);
            if (!ls[i]) ++sum_s[c];
            else ++sum_l[c + 1];
        }
        return;
    }

    // Allocated before the region: bad_alloc must not be thrown inside it.
    const std::size_t stride = 2 * symbols + 16;
    std::vector<I> local(max_threads * stride, 0);
    std::size_t team_size = 1;
#pragma omp parallel default(none) shared(s, ls, local, team_size) firstprivate(n, symbols, stride)
    {
        std::size_t threads = 1;
        std::size_t thread = 0;
#ifdef _OPENMP
        threads = static_cast<std::size_t>(omp_get_num_threads());
        thread = static_cast<std::size_t>(omp_get_thread_num());
#endif
        // team_size is read only after the region (implicit barrier), so nowait.
#pragma omp single nowait
        team_size = threads;

        const std::size_t begin = n * thread / threads;
        const std::size_t end = n * (thread + 1) / threads;
        I* const to_sum_s = local.data() + thread * stride;
        I* const to_sum_l = to_sum_s + symbols;
        for (std::size_t i = begin; i < end; ++i) {
            const auto c = static_cast<std::size_t>(s[i]);
            if (!ls[i]) ++to_sum_s[c];
            else ++to_sum_l[c + 1];
        }
    }
    // Merge: team_size * 2 * symbols additions, small next to n.
    for (std::size_t t = 0; t < team_size; ++t) {
        const I* const from_sum_s = local.data() + t * stride;
        const I* const from_sum_l = from_sum_s + symbols;
        for (std::size_t c = 0; c < symbols; ++c) {
            sum_s[c] += from_sum_s[c];
            sum_l[c] += from_sum_l[c];
        }
    }
}

// Returns the LMS positions (S-type with an L-type left neighbour) in text
// order and sets lms_map[lms[k]] = k; lms_map must already hold -1 everywhere.
//
// The k-th LMS position depends on how many come before it, so this is again
// an order-preserving compaction. Unlike extract_sorted_lms, the number of LMS
// positions is not known in advance, and lms must not be allocated inside a
// parallel region (bad_alloc). So: one region counts the LMS positions per
// block, the offsets (exclusive prefix sum) and lms are computed outside, and
// a second region writes them. Blocks are fixed in advance (one per possible
// thread) and both regions share them through schedule(static), so a block's
// offset matches the block regardless of which thread processes it.
template <class I>
std::vector<I> find_lms_positions(const std::vector<std::uint8_t>& ls, std::vector<I>& lms_map) {
    const std::size_t n = ls.size();
    std::size_t blocks = 1;
#ifdef _OPENMP
    blocks = static_cast<std::size_t>(omp_get_max_threads());
#endif
    // Positions 1..n-1 can be LMS (position 0 has no left neighbour).
    const std::size_t candidates = n - 1;
    std::vector<ThreadCount> counts(blocks);

#pragma omp parallel for schedule(static) default(none) shared(ls, counts) \
    firstprivate(blocks, candidates) if(candidates >= kParallelThreshold)
    for (std::size_t b = 0; b < blocks; ++b) {
        const std::size_t begin = 1 + candidates * b / blocks;
        const std::size_t end = 1 + candidates * (b + 1) / blocks;
        std::size_t count = 0;
        for (std::size_t i = begin; i < end; ++i) {
            count += (!ls[i - 1] && ls[i]) ? std::size_t{1} : std::size_t{0};
        }
        counts[b].value = count;
    }

    std::size_t total = 0;
    for (std::size_t b = 0; b < blocks; ++b) {
        const std::size_t count = counts[b].value;
        counts[b].value = total;
        total += count;
    }
    std::vector<I> lms(total);

#pragma omp parallel for schedule(static) default(none) shared(ls, lms_map, lms, counts) \
    firstprivate(blocks, candidates) if(candidates >= kParallelThreshold)
    for (std::size_t b = 0; b < blocks; ++b) {
        const std::size_t begin = 1 + candidates * b / blocks;
        const std::size_t end = 1 + candidates * (b + 1) / blocks;
        std::size_t k = counts[b].value;
        for (std::size_t i = begin; i < end; ++i) {
            if (!ls[i - 1] && ls[i]) {
                lms_map[i] = static_cast<I>(k);
                lms[k] = static_cast<I>(i);
                ++k;
            }
        }
    }
    return lms;
}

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
    count_bucket_sizes(s, ls, upper, sum_l, sum_s);
    for (I i = 0; i <= upper; ++i) {
        sum_s[i] += sum_l[i];
        if (i < upper) sum_l[i + 1] += sum_s[i];
    }

    std::vector<I> buf(static_cast<std::size_t>(upper) + 1);
    const auto induce = [&](const std::vector<I>& lms) {
        // Stays sequential: the compiler turns this into memset, which writes
        // large blocks faster than a parallel loop of ordinary stores (measured).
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

    // Stays a sequential fill (memset), as in induce.
    std::vector<I> lms_map(static_cast<std::size_t>(n) + 1, -1);
    const std::vector<I> lms = find_lms_positions(ls, lms_map);
    const I m = static_cast<I>(lms.size());

    induce(lms);

    if (m) {
        // After the first induce, sa holds every suffix; it is rebuilt from
        // scratch by the final induce, so it may be overwritten here.
        std::vector<I> sorted_lms = extract_sorted_lms(sa, lms_map, m);
        std::vector<I> rec_s(static_cast<std::size_t>(m));
        const I rec_upper = name_lms_substrings(s, n, lms, lms_map, sorted_lms, rec_s, sa);
        const auto rec_sa = sa_is<I, I>(rec_s.data(), m, rec_upper);
        // Map back: each element independently reads one LMS position.
#pragma omp parallel for schedule(static) default(none) shared(sorted_lms, lms, rec_sa) \
    if(sorted_lms.size() >= kParallelThreshold)
        for (std::size_t i = 0; i < sorted_lms.size(); ++i) {
            sorted_lms[i] = lms[static_cast<std::size_t>(rec_sa[i])];
        }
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
    // Each element is widened independently (read sa[i], write result[i + 1]).
#pragma omp parallel for schedule(static) default(none) shared(sa, result) \
    if(sa.size() >= kParallelThreshold)
    for (std::size_t i = 0; i < sa.size(); ++i) {
        result[i + 1] = static_cast<std::size_t>(sa[i]);
    }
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
