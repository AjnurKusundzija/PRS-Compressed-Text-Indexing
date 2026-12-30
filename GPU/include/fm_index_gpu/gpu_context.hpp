#pragma once
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <map>
namespace fm_index_gpu {
using U = uint32_t;
struct Unavailable : std::runtime_error {
    using std::runtime_error::runtime_error;
};
enum class Version { V1, V2, V3 };
struct Options {
    bool host = false;
    U width = 128;
    int device = -1;
    U max_groups = UINT32_MAX;
    size_t gather_threshold = 65536; // provisional
    size_t max_hits = 64ull << 20;
    Version version = Version::V1;
    bool detect_period = true;
    U segment_bytes = 16u << 20;
};
struct Engine;
// Reuse sequentially. Each index retains shared ownership of its context.
class GpuContext {
  public:
    explicit GpuContext(Options options = {});
    std::string device() const;
    U driver() const;
    std::shared_ptr<Engine> engine;
};
} // namespace fm_index_gpu
