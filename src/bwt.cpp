#include "fm_index/bwt.hpp"

#include <limits>
#include <stdexcept>

namespace fm_index {
namespace {

// Below this many rows, starting a parallel region costs more than the loop.
constexpr std::size_t kParallelThreshold = std::size_t{1} << 16;

} // namespace

std::vector<BwtSymbol> build_bwt(
    std::string_view text,
    const std::vector<std::size_t>& suffix_array) {
    if (text.size() == std::numeric_limits<std::size_t>::max()) {
        throw std::length_error("Text is too large to append a sentinel");
    }
    const std::size_t n = text.size() + 1;
    if (suffix_array.size() != n) {
        throw std::invalid_argument("Suffix array size must equal text size plus one");
    }

    std::vector<BwtSymbol> bwt(n);
    bool invalid = false;
    // Rows are independent (read SA[row], write bwt[row]), so threads get equal
    // contiguous blocks. An exception must not leave the parallel region: invalid
    // positions are only flagged here (OR-reduced) and reported after the loop.
#pragma omp parallel for schedule(static) default(none) shared(text, suffix_array, bwt) \
    firstprivate(n) reduction(||: invalid) if(n >= kParallelThreshold)
    for (std::size_t row = 0; row < n; ++row) {
        const std::size_t position = suffix_array[row];
        if (position > text.size()) {
            invalid = true;
            continue;
        }
        // The sentinel precedes position 0 in the cyclic, terminated text.
        // Otherwise position - 1 is always a byte of the original text.
        bwt[row] = position == 0
            ? bwt_sentinel
            : static_cast<BwtSymbol>(static_cast<unsigned char>(text[position - 1]) + 1U);
    }
    if (invalid) {
        throw std::invalid_argument("Suffix array position is outside the text");
    }
    return bwt;
}

} // namespace fm_index
