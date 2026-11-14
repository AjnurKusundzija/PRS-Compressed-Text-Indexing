#include "fm_index/fm_index.hpp"

#include "fm_index/backward_search.hpp"
#include "fm_index/locate.hpp"
#include "fm_index/suffix_array.hpp"

#include <stdexcept>
#include <utility>

namespace fm_index {
namespace {

std::vector<std::size_t> build_checked_suffix_array(
    std::string_view text, std::size_t checkpoint_spacing, SortProgress progress) {
    if (checkpoint_spacing == 0) {
        throw std::invalid_argument("Checkpoint spacing must be positive");
    }
    return build_suffix_array(text, progress);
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

} // namespace

FMIndex::FMIndex(std::string_view text, std::size_t checkpoint_spacing, SortProgress progress)
    : suffix_array_(build_checked_suffix_array(text, checkpoint_spacing, progress)),
      occ_(build_rank(text, suffix_array_, c_table_, checkpoint_spacing)) {
}

std::size_t FMIndex::count(std::string_view pattern) const {
    return backward_search(pattern, c_table_, occ_).size();
}

std::vector<std::size_t> FMIndex::locate(std::string_view pattern) const {
    const auto matches = backward_search(pattern, c_table_, occ_);
    return fm_index::locate(suffix_array_, matches);
}

} // namespace fm_index
