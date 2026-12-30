#pragma once
#include "gpu_context.hpp"
#include <string_view>
#include <vector>
namespace fm_index_gpu {
struct Run {
    U symbol, length;
};
using Patterns = std::vector<std::string_view>;
using Positions = std::vector<size_t>;
struct IndexData;
class GpuFMIndex {
    std::shared_ptr<IndexData> d;

  public:
    explicit GpuFMIndex(std::string_view, size_t spacing = 256, GpuContext context = GpuContext());
    size_t size() const;
    size_t checkpoint_spacing() const;
    size_t rank(U, size_t) const;
    std::pair<size_t, size_t> rank_pair(U, size_t, size_t) const;
    size_t count(std::string_view) const;
    Positions locate(std::string_view) const;
    Positions count_many(const Patterns &) const;
    std::vector<Positions> locate_many(const Patterns &) const;
    std::vector<Run> rle() const;
    std::string path() const;
    std::string construction_path() const;
    U period() const;
    std::pair<std::vector<U>, std::vector<U>> export_rows(size_t start, size_t count) const;
    Positions locate_slice(std::string_view pattern, size_t first, size_t count) const;
    std::vector<U> suffix_array() const;
    std::vector<U> bwt() const;
    std::vector<U> c_table() const;
};
} // namespace fm_index_gpu
