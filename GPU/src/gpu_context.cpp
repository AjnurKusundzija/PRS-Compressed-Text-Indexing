#include "internal.hpp"
namespace fm_index_gpu {
GpuContext::GpuContext(Options o) : engine(make_shared<Engine>(o)) {}
string GpuContext::device() const { return engine->name; }
U GpuContext::driver() const { return engine->driver; }
Engine::Engine(Options o) : opt(o) {
    if ((o.width != 128 && o.width != 256) || !o.max_groups)
        throw invalid_argument("Invalid workgroup or dispatch limit");
    vk::ApplicationInfo app("FM", 1, nullptr, 0, VK_API_VERSION_1_1);
    auto instance = vk::createInstanceUnique(vk::InstanceCreateInfo({}, &app));
    auto devices = instance->enumeratePhysicalDevices();
    U selected = UINT32_MAX, q = 0;
    int best = -1;
    for (U i = 0; i < devices.size(); ++i) {
        auto props = devices[i].getProperties();
        auto queues = devices[i].getQueueFamilyProperties();
        for (U j = 0; j < queues.size(); ++j)
            if (queues[j].queueFlags & vk::QueueFlagBits::eCompute) {
                string label = props.deviceName.data();
                cerr << "compute " << i << " " << label << " queue " << j << "\n";
                int score = label.find("Iris") != string::npos && label.find("Xe") != string::npos
                                ? 2
                            : props.deviceType == vk::PhysicalDeviceType::eCpu ? 0
                                                                               : 1;
                if ((o.device < 0 || i == U(o.device)) && score > best) {
                    best = score;
                    selected = i;
                    q = j;
                }
                break;
            }
    }
    if (selected == UINT32_MAX) {
        if (o.device >= 0)
            throw invalid_argument("Unknown compute device");
        throw Unavailable("No compute device");
    }
    auto dev = devices[selected];
    auto p = dev.getProperties();
    auto l = p.limits;
    if (p.apiVersion < VK_API_VERSION_1_1 || l.maxComputeWorkGroupInvocations < o.width ||
        l.maxComputeWorkGroupSize[0] < o.width || l.maxPerStageDescriptorStorageBuffers < 7 ||
        l.maxDescriptorSetStorageBuffers < 7 || l.maxComputeSharedMemorySize < 8192)
        throw Unavailable("Need Vulkan 1.1, 7 storage buffers and requested workgroup");
    name = p.deviceName.data();
    driver = p.driverVersion;
    auto props = dev.getProperties2<vk::PhysicalDeviceProperties2,
                                    vk::PhysicalDeviceMaintenance3Properties>();
    limit = U(min<uint64_t>(
        l.maxStorageBufferRange,
        props.get<vk::PhysicalDeviceMaintenance3Properties>().maxMemoryAllocationSize));
    maxAllocations = l.maxMemoryAllocationCount;
    groups = min(o.max_groups, l.maxComputeWorkGroupCount[0]);
    bits = l.timestampComputeAndGraphics ? dev.getQueueFamilyProperties()[q].timestampValidBits : 0;
    period = l.timestampPeriod;
    cerr << name << " type " << vk::to_string(p.deviceType) << " driver " << driver << " queue "
         << q << " width " << o.width << " shared " << l.maxComputeSharedMemorySize << " groups "
         << groups << " maxStorageBufferRange " << l.maxStorageBufferRange
         << " maxMemoryAllocationSize "
         << props.get<vk::PhysicalDeviceMaintenance3Properties>().maxMemoryAllocationSize
         << " range " << limit << " allocations " << maxAllocations << " timestamp bits " << bits
         << "\n";
    bool hasBudget = false;
    for (auto ext : dev.enumerateDeviceExtensionProperties())
        if (string(ext.extensionName.data()) == VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)
            hasBudget = true;
    auto mem = dev.getMemoryProperties();
    vk::PhysicalDeviceMemoryBudgetPropertiesEXT stats;
    if (hasBudget)
        stats = dev.getMemoryProperties2<vk::PhysicalDeviceMemoryProperties2,
                                         vk::PhysicalDeviceMemoryBudgetPropertiesEXT>()
                    .get<vk::PhysicalDeviceMemoryBudgetPropertiesEXT>();
    budget = 0;
    for (U i = 0; i < mem.memoryHeapCount; ++i) {
        auto heap = mem.memoryHeaps[i];
        auto available = hasBudget
                             ? stats.heapBudget[i] - min(stats.heapBudget[i], stats.heapUsage[i])
                             : heap.size;
        cerr << "heap " << i << " size " << heap.size << " available " << available << "\n";
        if (heap.flags & vk::MemoryHeapFlagBits::eDeviceLocal)
            budget = max<uint64_t>(budget, available);
    }
    budget = budget / 4 * 3;
    bool coherent = false;
    for (U i = 0; i < mem.memoryTypeCount; ++i) {
        auto t = mem.memoryTypes[i];
        cerr << "type " << i << " heap " << t.heapIndex << " " << vk::to_string(t.propertyFlags)
             << "\n";
        auto flags =
            vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent;
        coherent |= (t.propertyFlags & flags) == flags;
    }
    if (!coherent)
        throw Unavailable("Kompute needs coherent host visible memory");
    manager = make_unique<kp::Manager>(selected, vector<U>{q});
    seq = manager->sequence(0, bits ? 1024 : 0);
}
// Kompute dispatch has fixed dimensions and only a transfer->compute barrier.
// Bind through Kompute and specify chunk sizes and dependencies here.
struct Command : kp::OpBase {
    shared_ptr<kp::Algorithm> algo;
    vector<U> params;
    U count = 0;
    void record(const vk::CommandBuffer &cb) override {
        auto stages = vk::PipelineStageFlagBits::eAllCommands | vk::PipelineStageFlagBits::eHost;
        vk::MemoryBarrier barrier(vk::AccessFlagBits::eMemoryWrite,
                                  vk::AccessFlagBits::eMemoryRead |
                                      vk::AccessFlagBits::eMemoryWrite);
        cb.pipelineBarrier(stages, stages, {}, barrier, {}, {});
        if (algo) {
            algo->setPushConstants(params.data(), 6, 4);
            algo->recordBindCore(cb);
            algo->recordBindPush(cb);
            cb.dispatch(count, 1, 1);
        }
    }
    void preEval(const vk::CommandBuffer &) override {}
    void postEval(const vk::CommandBuffer &) override {}
};
void Engine::dispatch(string shader, vector<Buffer> buffers, U count, U n, U k, U shift, U m, U h) {
    string key = shader;
    for (auto &b : buffers)
        key += ":" + to_string(uintptr_t(b.get()));
    auto &algo = pipelines[key];
    if (!algo) {
        ifstream f(string(SPV_DIR) + "/" + shader + to_string(opt.width) + ".spv",
                   ios::binary | ios::ate);
        auto len = f.tellg();
        if (len <= 0 || len % 4)
            throw runtime_error("Invalid SPIR-V " + shader);
        vector<U> code(len / 4);
        if (!f.seekg(0).read((char *)code.data(), len))
            throw runtime_error("Read SPIR-V " + shader);
        algo = manager->algorithm<U, U>(buffers, code, {1, 1, 1}, {}, vector<U>(6));
    }
    for (U base = 0; base < count;) {
        auto cmd = make_shared<Command>();
        cmd->params = {base, n, k, shift, m, h};
        cmd->count = min(groups, count - base);
        cmd->algo = algo;
        seq->record(cmd);
        base += cmd->count;
        if (++pending >= 1000)
            flush();
    }
}
void Engine::flush() {
    if (!pending)
        return;
    seq->record(make_shared<Command>());
    seq->eval();
    if (bits) {
        auto t = seq->getTimestamps();
        gpu += double((t.back() - t.front()) & (UINT64_MAX >> (64 - bits))) * period / 1e6;
    }
    cancel();
}
void Engine::sync(vector<Buffer> buffers, bool toDevice) {
    flush();
    if (opt.host)
        return;
    auto t = Clock::now();
    if (toDevice)
        seq->record<kp::OpTensorSyncDevice>(buffers);
    else
        seq->record<kp::OpTensorSyncLocal>(buffers);
    ++pending;
    flush();
    (toDevice ? upload : download) += ms(t);
}
} // namespace fm_index_gpu
