#include "fm_index/c_table.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace fm_index {
namespace {

// Below this many symbols, starting a parallel region costs more than counting.
constexpr std::size_t kParallelThreshold = std::size_t{1} << 16;

using Histogram = std::array<std::size_t, bwt_alphabet_size>;

// One histogram per thread, aligned to a cache line so neighbouring slots never
// share a line (257 counters = 2056 B, which is not a multiple of 64 B).
struct alignas(64) ThreadHistogram {
    Histogram counts{};
};

// Counts symbols of data[begin, end) into counts. Returns false (without
// throwing, so it is safe inside a parallel region) on a symbol >= 257.
bool count_range(const BwtSymbol* data, std::size_t begin, std::size_t end, Histogram& counts) {
    // Four independent histograms avoid a store-to-load dependency chain when
    // the same symbol repeats (the alphabet is small, so this is common).
    std::array<Histogram, 4> parts{};
    std::size_t i = begin;
    for (; i + 4 <= end; i += 4) {
        const BwtSymbol a = data[i];
        const BwtSymbol b = data[i + 1];
        const BwtSymbol c = data[i + 2];
        const BwtSymbol d = data[i + 3];
        if (std::max(std::max(a, b), std::max(c, d)) >= bwt_alphabet_size) {
            return false;
        }
        ++parts[0][a];
        ++parts[1][b];
        ++parts[2][c];
        ++parts[3][d];
    }
    for (; i < end; ++i) {
        if (data[i] >= bwt_alphabet_size) {
            return false;
        }
        ++parts[0][data[i]];
    }
    for (std::size_t symbol = 0; symbol < bwt_alphabet_size; ++symbol) {
        counts[symbol] = parts[0][symbol] + parts[1][symbol] + parts[2][symbol] + parts[3][symbol];
    }
    return true;
}

} // namespace

CTable build_c_table(const std::vector<BwtSymbol>& bwt) {
    const std::size_t n = bwt.size();
    const BwtSymbol* const data = bwt.data();

    // Slots are allocated before the region: an allocation failure must not
    // throw inside it. A team is never larger than omp_get_max_threads().
    std::size_t max_threads = 1;
#ifdef _OPENMP
    max_threads = static_cast<std::size_t>(omp_get_max_threads());
#endif
    std::vector<ThreadHistogram> per_thread(max_threads);
    std::size_t team_size = 1;
    bool invalid = false;

    // Each thread counts one contiguous, equal block into a private histogram
    // on its own stack (8 KB, stays in L1), then writes it once to its slot.
    // No atomics in the hot loop; invalid symbols are only OR-reduced here and
    // reported after the region.
#pragma omp parallel default(none) shared(data, per_thread, team_size) firstprivate(n) \
    reduction(||: invalid) if(n >= kParallelThreshold)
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
        Histogram local;
        if (count_range(data, begin, end, local)) {
            per_thread[thread].counts = local;
        } else {
            invalid = true;
        }
    }
    if (invalid) {
        throw std::invalid_argument("BWT symbol is outside the encoded alphabet");
    }

    // Merge: p * 257 additions, too little work to parallelize.
    CTable table{};
    for (std::size_t thread = 0; thread < team_size; ++thread) {
        for (std::size_t symbol = 0; symbol < bwt_alphabet_size; ++symbol) {
            table[symbol] += per_thread[thread].counts[symbol];
        }
    }
    if (table[bwt_sentinel] != 1) {
        throw std::invalid_argument("BWT must contain exactly one sentinel");
    }

    // Replace each frequency with the sum of frequencies before it.
    // Save the frequency before overwriting it; no second table is needed.
    // The scan has a true dependency (C[s] needs C[s-1]) but only 257 elements,
    // so it stays sequential.
    std::size_t smaller_symbols = 0;
    for (std::size_t symbol = 0; symbol < table.size(); ++symbol) {
        const std::size_t frequency = table[symbol];
        table[symbol] = smaller_symbols;
        smaller_symbols += frequency;
    }
    return table;
}

} // namespace fm_index
