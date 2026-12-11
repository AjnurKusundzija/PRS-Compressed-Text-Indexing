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

// Induce rule for one element: v was read from slot i of sa. Returns the
// symbol c1 = s[v - 1] if v - 1 has the type the scan places (L for the
// left-to-right scan, S for the right-to-left one), otherwise -1.
// The type of v - 1 is derived from the neighbouring characters c1 and
// c0 = s[v] (one memory access instead of a second random read of a type
// array). When c1 == c0, v - 1 has the type of v, and that is known from the
// slot i: slots below sum_s[c0] are the L-part of bucket c0, the rest its S-part.
template <class T, class I>
inline I induced_symbol(bool l_scan, const T* s, const I* sum_s, I v, I i) {
    if (v < 1) return -1;
    const T c1 = s[v - 1];
    const T c0 = s[v];
    const bool take = l_scan ? (c1 > c0 || (c1 == c0 && i < sum_s[c0]))
                             : (c1 < c0 || (c1 == c0 && i >= sum_s[c0]));
    return take ? static_cast<I>(c1) : I{-1};
}

// Serial induce scan (one function for both directions, like the parallel one).
template <class T, class I>
void induce_scan_serial(bool l_scan, const T* s, I n, const I* sum_s, I* sa, I* buf) {
    if (l_scan) {
        for (I i = 0; i < n; ++i) {
            const I v = sa[i];
            const I c = induced_symbol(true, s, sum_s, v, i);
            if (c >= 0) sa[buf[c]++] = v - 1;
        }
    } else {
        for (I i = n - 1; i >= 0; --i) {
            const I v = sa[i];
            const I c = induced_symbol(false, s, sum_s, v, i);
            if (c >= 0) sa[--buf[c + 1]] = v - 1;
        }
    }
}

#ifdef _OPENMP
// Pipelined induce scan (OpenMP tasks). A scan reads its own writes and the
// order of the bucket pointers decides the result, so the placement stays
// sequential; what runs in parallel is the expensive part: reading s[v - 1],
// s[v] at random positions. The scan is cut into blocks of kInduceBlock slots
// (counted from the left for the L-scan, from the right for the S-scan) and
// every block k gets two tasks:
//   prepare(k): the whole team computes induced_symbol for every slot of the
//               block into a ring buffer (taskloop);
//   place(k):   one thread, in scan order, places v - 1 using the prepared
//               symbol.
// Dependences: place(k) after prepare(k) and after place(k - 1) (scan order);
// prepare(k + ring) after place(k) (they share a ring slot). So while one
// thread places block k, the others already prepare blocks k + 1, k + 2.
// A slot written by place after it could have been prepared is marked dirty
// and recomputed by place; the result is identical to the serial scan.
// prepare reads sa while place writes it, so those accesses are atomic (plain
// loads and stores on x86, but without a data race in the C++ sense).
constexpr std::size_t kInduceBlock = std::size_t{1} << 16;
constexpr int kInduceRing = 3;  // more blocks ahead -> more stale (dirty) slots
constexpr std::size_t kParallelInduceThreshold = 4 * kInduceBlock;
// One thread places, the rest prepare: with 2 threads a single helper does not
// cover the task overhead (measured: slower than the serial scan on both inputs).
constexpr int kMinInduceThreads = 4;

template <class T, class I>
void induce_scan_parallel(bool l_scan, const T* s, I n, const I* sum_s, I* sa, I* buf, I* code,
                          std::uint8_t* dirty) {
    const I block = static_cast<I>(kInduceBlock);
    const I ring = kInduceRing;
    const I blocks = (n + block - 1) / block;
    const int team = omp_get_max_threads();
    // Dependence objects: one per ring slot, one for the order of place tasks.
    char slot_dep[kInduceRing] = {};
    char* const dep = slot_dep;
    char order = 0;

#pragma omp parallel default(none) shared(order) \
    firstprivate(l_scan, s, n, sum_s, sa, buf, code, dirty, block, ring, blocks, team, dep)
#pragma omp single
    for (I k = 0; k < blocks; ++k) {
        const I slot = k % ring;
        const I begin = l_scan ? k * block : std::max<I>(0, n - (k + 1) * block);
        const I end = l_scan ? std::min<I>(n, (k + 1) * block) : n - k * block;
        I* const c = code + static_cast<std::size_t>(slot) * kInduceBlock;
        std::uint8_t* const d = dirty + static_cast<std::size_t>(slot) * kInduceBlock;

#pragma omp task default(none) depend(out: dep[slot]) \
    firstprivate(l_scan, s, sum_s, sa, c, begin, end, team)
        {
            // taskloop ends with an implicit taskgroup: prepare(k) is finished
            // only when all chunks of the block are.
#pragma omp taskloop default(none) num_tasks(team) firstprivate(l_scan, s, sum_s, sa, c, begin)
            for (I j = begin; j < end; ++j) {
                I v;
#pragma omp atomic read
                v = sa[j];
                c[j - begin] = induced_symbol(l_scan, s, sum_s, v, j);
            }
        }

#pragma omp task default(none) depend(in: dep[slot]) depend(inout: order) \
    firstprivate(l_scan, s, n, sum_s, sa, buf, c, d, dirty, block, ring, k, begin, end)
        {
            // Writes into blocks k .. k + ring - 1 may hit slots that are
            // already (being) prepared: those are marked dirty.
            const long long reach = static_cast<long long>(k + ring) * block;
            const I window_hi = static_cast<I>(std::min<long long>(reach, n));      // L-scan
            const I window_lo = static_cast<I>(std::max<long long>(n - reach, 0));  // S-scan
            const I step = l_scan ? 1 : -1;
            const I first = l_scan ? begin : end - 1;
            const I last = l_scan ? end : begin - 1;
            for (I j = first; j != last; j += step) {
                const I v = sa[j];  // only place tasks write sa, one at a time
                I sym = c[j - begin];
                if (d[j - begin]) {
                    d[j - begin] = 0;
                    sym = induced_symbol(l_scan, s, sum_s, v, j);
                }
                if (sym < 0) continue;
                const I p = l_scan ? buf[sym]++ : --buf[sym + 1];
#pragma omp atomic write
                sa[p] = v - 1;
                if (l_scan ? p < window_hi : p >= window_lo) {
                    const I kb = l_scan ? p / block : (n - 1 - p) / block;
                    const I kb_begin = l_scan ? kb * block : std::max<I>(0, n - (kb + 1) * block);
                    dirty[static_cast<std::size_t>(kb % ring) * kInduceBlock +
                          static_cast<std::size_t>(p - kb_begin)] = 1;
                }
            }
        }
    }
}
#endif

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
#ifdef _OPENMP
    // Pipelined scans need several threads and enough blocks to pay off.
    // Ring buffers (~1 MB) are allocated here, outside any parallel region.
    const bool parallel_induce = omp_get_max_threads() >= kMinInduceThreads &&
                                 static_cast<std::size_t>(n) >= kParallelInduceThreshold;
    std::vector<I> code(parallel_induce ? kInduceRing * kInduceBlock : 0);
    std::vector<std::uint8_t> dirty(parallel_induce ? kInduceRing * kInduceBlock : 0, 0);
#endif
    // always_inline: with the parallel branch the lambda grew, GCC stopped
    // inlining it into sa_is, and the serial path (1 thread) got ~7 % slower
    // on the whole SA phase (measured; the out-of-line lambda reaches every
    // captured variable through the closure).
    const auto induce = [&](const std::vector<I>& lms) __attribute__((always_inline)) {
        // Stays sequential: the compiler turns this into memset, which writes
        // large blocks faster than a parallel loop of ordinary stores (measured).
        std::fill(sa.begin(), sa.end(), I{-1});
        std::copy(sum_s.begin(), sum_s.end(), buf.begin());
        for (I d : lms) {
            if (d == n) continue;
            sa[buf[s[d]]++] = d;
        }
        // Types of the induced suffixes come from induced_symbol (no random
        // read of ls).
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        sa[buf[s[n - 1]]++] = n - 1;  // the last suffix is always L-type
#ifdef _OPENMP
        if (parallel_induce) {
            induce_scan_parallel(true, s, n, sum_s.data(), sa.data(), buf.data(), code.data(),
                                 dirty.data());
            std::copy(sum_l.begin(), sum_l.end(), buf.begin());
            induce_scan_parallel(false, s, n, sum_s.data(), sa.data(), buf.data(), code.data(),
                                 dirty.data());
            return;
        }
#endif
        induce_scan_serial(true, s, n, sum_s.data(), sa.data(), buf.data());
        std::copy(sum_l.begin(), sum_l.end(), buf.begin());
        induce_scan_serial(false, s, n, sum_s.data(), sa.data(), buf.data());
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
