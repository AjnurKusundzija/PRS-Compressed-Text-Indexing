#pragma once
#include "fm_index_gpu/gpu_fm_index.hpp"
#include "fm_index_gpu/buffer_pool.hpp"
#include <kompute/Kompute.hpp>
#include <algorithm>
#include <chrono>
#include <set>
#include <iostream>
#include <fstream>
namespace fm_index_gpu {
using namespace std;
using Clock = chrono::steady_clock;
inline double ms(Clock::time_point t) {
    return chrono::duration<double, milli>(Clock::now() - t).count();
}
inline U *ptr(const Buffer &b) { return b->data<U>(); }
inline U divup(U n, U w) { return n / w + (n % w != 0); }
inline void pack(U *dst, string_view s, U offset = 0) {
    for (unsigned char c : s) {
        if (offset % 4 == 0)
            dst[offset / 4] = 0;
        dst[offset / 4] |= U(c) << (8 * (offset % 4));
        ++offset;
    }
}
struct Engine {
    Options opt;
    string name;
    U driver, limit, bits, groups, maxAllocations;
    uint64_t budget;
    float period;
    unique_ptr<kp::Manager> manager;
    BufferPool pool;
    map<string, shared_ptr<kp::Algorithm>> pipelines;
    shared_ptr<kp::Sequence> seq;
    set<U> live;
    U pending = 0;
    double gpu = 0, allocation = 0, upload = 0, download = 0;
    map<string, pair<double, double>> stages;
    explicit Engine(Options);
    U blocks(U n) const { return divup(n, opt.width); }
    U check(uint64_t n) const {
        if (n > limit / 4)
            throw length_error("Buffer exceeds uint32 or Vulkan storage/allocation range");
        return U(n);
    }
    Buffer buf(string key, size_t n, bool io = false) { return pool.acquire(*this, key, n, io); }
    void dispatch(string name, vector<Buffer> buffers, U count, U n, U k = 0, U shift = 0, U m = 0,
                  U h = 0);
    void sync(vector<Buffer> buffers, bool toDevice);
    void flush();
    void cancel() {
        seq->clear();
        pending = 0;
    }
    void scan(Buffer a, Buffer b, U n, U depth = 0);
    void radix(Buffer sa, Buffer rank, Buffer dst, U n, U k, U shift);
    template <class F> void stage(string key, F fn) {
        auto t = Clock::now();
        double start = gpu;
        fn();
        flush();
        stages[key] = {ms(t), gpu - start};
    }
};
struct IndexData {
    shared_ptr<Engine> owner;
    Engine &e;
    U id = 0, n = 0, b = 0, rows = 0;
    size_t spacing;
    Buffer sa, bwt, c, columns, table;
    string path, construction = "v1 doubling";
    bool v2() const { return e.opt.version != Version::V1; }
    bool v3() const { return e.opt.version == Version::V3; }
    U period = 0, runCount = 0;
    bool implicit(string_view text);
    void suffixV2(Buffer);
    void doubling(Buffer, Buffer, U, U);
    vector<U> read(Buffer, U);
    Positions queryV2(const Patterns &, vector<Positions> *);
    pair<size_t, size_t> rankV2(U, U, U);
    explicit IndexData(GpuContext ctx) : owner(ctx.engine), e(*owner) {
        while (e.live.count(id))
            ++id;
        e.live.insert(id);
    }
    ~IndexData() { e.live.erase(id); }
    Buffer output(string key, size_t count) {
        return e.buf("out" + to_string(id) + key, count, !v2());
    }
    void suffix(Buffer words);
    void transform(Buffer words);
    void checkpoints();
    vector<pair<U, U>> search(const Patterns &);
};
} // namespace fm_index_gpu
