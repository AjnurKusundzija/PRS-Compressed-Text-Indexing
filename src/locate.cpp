#include "fm_index/locate.hpp"

#include <algorithm>
#include <stdexcept>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace fm_index {
namespace {

// Below this many matches, starting a parallel region costs more than the work.
constexpr std::size_t kParallelThreshold = std::size_t{1} << 16;

#ifdef _OPENMP
// Ranges shorter than this are sorted/merged serially instead of spawning tasks.
constexpr std::size_t kTaskCutoff = std::size_t{1} << 14;

// Merges the sorted ranges a[0, na) and b[0, nb) into out (disjoint from both).
// Large merges are split in two independent halves: the median of the longer
// range is searched in the other one, so both halves have no data dependency.
void merge_ranges(const std::size_t* a, std::size_t na, const std::size_t* b, std::size_t nb,
                  std::size_t* out) {
    if (na < nb) {
        std::swap(a, b);
        std::swap(na, nb);
    }
    if (na + nb < kTaskCutoff) {
        std::merge(a, a + na, b, b + nb, out);
        return;
    }
    const std::size_t ma = na / 2;
    const std::size_t mb = static_cast<std::size_t>(std::lower_bound(b, b + nb, a[ma]) - b);
#pragma omp task default(none) firstprivate(a, b, ma, mb, out)
    merge_ranges(a, ma, b, mb, out);
    merge_ranges(a + ma, na - ma, b + mb, nb - mb, out + ma + mb);
#pragma omp taskwait
}

// Sorts data[0, n). The result ends in tmp[0, n) if to_tmp, otherwise in data.
// Each level sorts both halves into the OTHER buffer and merges them back, so
// there is no copy pass except in the serial base case.
void merge_sort(std::size_t* data, std::size_t* tmp, std::size_t n, bool to_tmp) {
    if (n < kTaskCutoff) {
        std::sort(data, data + n);
        if (to_tmp) {
            std::copy(data, data + n, tmp);
        }
        return;
    }
    const std::size_t half = n / 2;
#pragma omp task default(none) firstprivate(data, tmp, half, to_tmp)
    merge_sort(data, tmp, half, !to_tmp);
    merge_sort(data + half, tmp + half, n - half, !to_tmp);
#pragma omp taskwait
    // Both halves are now in the buffer opposite to the destination.
    const std::size_t* const from = to_tmp ? data : tmp;
    std::size_t* const to = to_tmp ? tmp : data;
    merge_ranges(from, half, from + half, n - half, to);
}
#endif

} // namespace

std::vector<std::size_t> locate(
    const std::vector<std::size_t>& suffix_array,
    SearchInterval matches) {
    if (suffix_array.empty()) {
        throw std::invalid_argument("Suffix array must include a sentinel position");
    }
    if (matches.begin > matches.end) {
        throw std::invalid_argument("Search interval must not be reversed");
    }
    if (matches.end > suffix_array.size()) {
        throw std::out_of_range("Search interval is outside the suffix array");
    }

    const std::size_t text_size = suffix_array.size() - 1;
    const std::size_t count = matches.size();

#ifdef _OPENMP
    if (count >= kParallelThreshold && omp_get_max_threads() > 1 && !omp_in_parallel()) {
        // Buffers are allocated before the regions: bad_alloc must not be thrown
        // inside one. The result is sorted into `positions` through `scratch`.
        std::vector<std::size_t> positions(count);
        std::vector<std::size_t> scratch(count);
        const std::size_t* const source = suffix_array.data() + matches.begin;
        std::size_t* const target = positions.data();
        std::size_t* const buffer = scratch.data();

        // Copy: iteration i reads SA[begin + i] and writes positions[i], so the
        // threads get equal contiguous blocks. An invalid position only sets a
        // flag (OR-reduced); the exception is thrown after the region.
        bool invalid = false;
#pragma omp parallel for schedule(static) default(none) shared(source, target) \
    firstprivate(count, text_size) reduction(||: invalid)
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t position = source[i];
            // A nonempty raw-byte pattern can never match the sentinel suffix.
            if (position >= text_size) {
                invalid = true;
            }
            target[i] = position;
        }
        if (invalid) {
            throw std::invalid_argument("Selected SA position is not inside the original text");
        }

        // SA order is suffix order; callers receive positions in original-text
        // order. One thread starts the recursion, the team executes its tasks.
#pragma omp parallel default(none) shared(target, buffer) firstprivate(count)
#pragma omp single nowait
        merge_sort(target, buffer, count, false);
        return positions;
    }
#endif

    std::vector<std::size_t> positions;
    positions.reserve(count);
    for (std::size_t row = matches.begin; row < matches.end; ++row) {
        const std::size_t position = suffix_array[row];
        // A nonempty raw-byte pattern can never match the sentinel suffix.
        if (position >= text_size) {
            throw std::invalid_argument("Selected SA position is not inside the original text");
        }
        positions.push_back(position);
    }
    std::sort(positions.begin(), positions.end());
    return positions;
}

} // namespace fm_index
