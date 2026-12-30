#pragma once
#include "gpu_context.hpp"
namespace kp {
class Tensor;
}
namespace fm_index_gpu {
using Buffer = std::shared_ptr<kp::Tensor>;
struct BufferPool {
    struct Slot {
        Buffer value;
        size_t bytes = 0;
    };
    std::map<std::string, Slot> slots;
    size_t used = 0, peak = 0;
    Buffer acquire(Engine &, std::string, size_t, bool io);
    void trim();
};
} // namespace fm_index_gpu
