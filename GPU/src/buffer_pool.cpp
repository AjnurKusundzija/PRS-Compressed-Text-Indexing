#include "internal.hpp"
namespace fm_index_gpu {
void BufferPool::trim() {
    for (auto it = slots.begin(); it != slots.end();) {
        if (it->second.value.use_count() == 1) {
            used -= it->second.bytes;
            it = slots.erase(it);
        } else
            ++it;
    }
}
Buffer BufferPool::acquire(Engine &e, string key, size_t count, bool io) {
    U n = e.check(max<size_t>(1, count));
    auto t = Clock::now();
    size_t bytes = size_t(n) * 4 * (io && !e.opt.host ? 2 : 1);
    auto it = slots.find(key);
    if (it != slots.end() && it->second.value->size() >= n)
        return it->second.value;
    if (it != slots.end() || used + bytes > e.budget) {
        e.flush();
        e.pipelines.clear();
        if (it != slots.end()) {
            used -= it->second.bytes;
            slots.erase(it);
        }
        if (used + bytes > e.budget)
            trim();
    }
    if (used + bytes > e.budget || slots.size() >= e.maxAllocations / 2)
        throw length_error("GPU memory or allocation budget exceeded");
    using Type = kp::Tensor::TensorTypes;
    vector<U> initial(io ? n : 0);
    auto b = e.manager->tensor(initial.data(), n, 4, kp::Tensor::TensorDataTypes::eUnsignedInt,
                               !io          ? Type::eStorage
                               : e.opt.host ? Type::eHost
                                            : Type::eDevice);
    slots[key] = {b, bytes};
    used += bytes;
    peak = max(peak, used);
    e.allocation += ms(t);
    return b;
}
} // namespace fm_index_gpu
