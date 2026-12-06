#include "fm_index/fm_index.hpp"

#include "fm_index/backward_search.hpp"
#include "fm_index/locate.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace fm_index {
namespace {

std::vector<std::size_t> build_checked_suffix_array(
    std::string_view text, std::size_t checkpoint_spacing) {
    if (checkpoint_spacing == 0) {
        throw std::invalid_argument("Checkpoint spacing must be positive");
    }
    return build_suffix_array(text);
}

// Keep BWT local until C has been built, then transfer its buffer into rank.
// Returning a prvalue constructs the rank member directly under C++17.
CheckpointRank build_rank(
    std::string_view text,
    const std::vector<std::size_t>& suffix_array,
    CTable& c_table,
    std::size_t checkpoint_spacing) {
    auto bwt = build_bwt(text, suffix_array);
    c_table = build_c_table(bwt);
    return CheckpointRank(std::move(bwt), checkpoint_spacing);
}

// Patterns handed to a thread at a time (schedule(dynamic, kBatchChunk)). Query
// cost varies with the pattern and its match count, so a dynamic schedule
// balances better than static; a chunk of 1 makes neighbouring threads write
// adjacent result elements (false sharing) and was 3-30x SLOWER than serial in
// the measurements (docs/openmp/results.md, section 5).
constexpr std::size_t kBatchChunk = 64;

// Below this many patterns there are fewer than 8 chunks to distribute, and
// starting a parallel region costs more than the work.
constexpr std::size_t kBatchThreshold = 8 * kBatchChunk;

// Checked before any parallel region: an exception must not leave one, and
// backward_search is otherwise unable to fail for a valid index.
void require_nonempty(const std::vector<std::string_view>& patterns) {
    for (const auto pattern : patterns) {
        if (pattern.empty()) {
            throw std::invalid_argument("Search pattern must not be empty");
        }
    }
}

} // namespace

FMIndex::FMIndex(std::string_view text, std::size_t checkpoint_spacing)
    : suffix_array_(build_checked_suffix_array(text, checkpoint_spacing)),
      occ_(build_rank(text, suffix_array_, c_table_, checkpoint_spacing)) {
}

std::size_t FMIndex::count(std::string_view pattern) const {
    return backward_search(pattern, c_table_, occ_).size();
}

std::vector<std::size_t> FMIndex::locate(std::string_view pattern) const {
    const auto matches = backward_search(pattern, c_table_, occ_);
    return fm_index::locate(suffix_array_, matches);
}

std::vector<std::size_t> FMIndex::count_many(const std::vector<std::string_view>& patterns) const {
    require_nonempty(patterns);
    const std::size_t count = patterns.size();
    std::vector<std::size_t> counts(count);
    const std::string_view* const input = patterns.data();
    std::size_t* const output = counts.data();
    const CTable& c_table = c_table_;
    const CheckpointRank& occ = occ_;

    // Iteration i reads patterns[i] and the shared read-only index and writes
    // counts[i]; no iteration depends on another.
#pragma omp parallel for schedule(dynamic, kBatchChunk) default(none) shared(input, output, c_table, occ) \
    firstprivate(count) if(count >= kBatchThreshold)
    for (std::size_t i = 0; i < count; ++i) {
        output[i] = backward_search(input[i], c_table, occ).size();
    }
    return counts;
}

std::vector<std::vector<std::size_t>> FMIndex::locate_many(
    const std::vector<std::string_view>& patterns) const {
    require_nonempty(patterns);
    const std::size_t count = patterns.size();
    std::vector<std::vector<std::size_t>> result(count);
    if (count < kBatchThreshold) {
        // Few patterns: parallelism, if any, is inside locate() for large intervals.
        for (std::size_t i = 0; i < count; ++i) {
            result[i] = locate(patterns[i]);
        }
        return result;
    }

    const std::string_view* const input = patterns.data();
    const CTable& c_table = c_table_;
    const CheckpointRank& occ = occ_;

    // Phase 1 (parallel): one SA interval per pattern.
    std::vector<SearchInterval> intervals(count);
    SearchInterval* const found = intervals.data();
#pragma omp parallel for schedule(dynamic, kBatchChunk) default(none) shared(input, found, c_table, occ) \
    firstprivate(count)
    for (std::size_t i = 0; i < count; ++i) {
        found[i] = backward_search(input[i], c_table, occ);
    }

    // Phase 2 (serial): exact-size result buffers, so no allocation (and no
    // possible bad_alloc) happens inside the next parallel region.
    for (std::size_t i = 0; i < count; ++i) {
        result[i].resize(intervals[i].size());
    }

    // Phase 3 (parallel): copy the SA rows of each interval and sort them.
    // An invalid row only sets a flag; the exception is thrown after the region.
    std::vector<std::size_t>* const output = result.data();
    const std::size_t* const suffix_array = suffix_array_.data();
    const std::size_t text_size = size();
    bool invalid = false;
#pragma omp parallel for schedule(dynamic, kBatchChunk) default(none) shared(found, output, suffix_array) \
    firstprivate(count, text_size) reduction(||: invalid)
    for (std::size_t i = 0; i < count; ++i) {
        std::vector<std::size_t>& positions = output[i];
        const std::size_t begin = found[i].begin;
        for (std::size_t k = 0; k < positions.size(); ++k) {
            const std::size_t position = suffix_array[begin + k];
            // A nonempty raw-byte pattern can never match the sentinel suffix.
            if (position >= text_size) {
                invalid = true;
            }
            positions[k] = position;
        }
        std::sort(positions.begin(), positions.end());
    }
    if (invalid) {
        throw std::invalid_argument("Selected SA position is not inside the original text");
    }
    return result;
}

} // namespace fm_index
