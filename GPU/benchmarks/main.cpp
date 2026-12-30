#include "dataset.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <map>
#include <memory>
#include <vector>
#include <iomanip>
#include <string_view>
#ifdef GPU_RUN
#include "internal.hpp"
using namespace fm_index_gpu;
using Index = GpuFMIndex;
#else
#include "fm_index/fm_index.hpp"
using Index = fm_index::FMIndex;
#ifdef _OPENMP
#include <omp.h>
#endif
#endif
using namespace std;
using Timer = chrono::steady_clock;
static double elapsed(Timer::time_point start) {
    return chrono::duration<double, milli>(Timer::now() - start).count();
}
struct Samples {
    vector<double> wall, gpu;
    string path;
    size_t batch = 0;
    void add(double time, double device = -1) {
        wall.push_back(time);
        if (device >= 0)
            gpu.push_back(device);
    }
};
double median(vector<double> v) {
    sort(v.begin(), v.end());
    return v[v.size() / 2];
}
int main(int argc, char **argv) try {
    if (argc != 7 && argc != 8)
        throw invalid_argument(
            "usage: benchmark dataset bytes mode width device threshold [v1|v2|v3]");
    string kind = argv[1], mode = argv[3];
    size_t n = stoull(argv[2]);
    if (n < 16 || n > 100ull * 1024 * 1024)
        throw length_error("Outside runner safety limit");
    if (kind != "random" && kind != "natural" && kind != "repetitive")
        throw invalid_argument("Unknown dataset");
    string device = "CPU", driver = "NA";
    int threads = 1;
    size_t peak = 0;
    map<string, Samples> times;
#ifdef GPU_RUN
    if (mode != "eHost" && mode != "eDevice")
        throw invalid_argument("Unknown mode");
    Options opts{mode == "eHost", U(stoul(argv[4])), stoi(argv[5]), 65535, stoull(argv[6])};
    if (argc == 8) {
        string v = argv[7];
        if (v == "v3")
            opts.version = Version::V3;
        else if (v == "v2")
            opts.version = Version::V2;
        else if (v != "v1")
            throw invalid_argument("Unknown version");
    }
    unique_ptr<GpuContext> ctx;
    for (int i = -1; i < 3; ++i) {
        ctx.reset();
        auto start = Timer::now();
        ctx = make_unique<GpuContext>(opts);
        if (i >= 0)
            times["setup"].add(elapsed(start));
    }
    device = ctx->device();
    driver = to_string(ctx->driver());
    auto &e = *ctx->engine;
    auto stamp = [&] { return e.gpu; };
    bool supported = e.bits != 0;
#else
#ifdef _OPENMP
    threads = omp_get_max_threads();
#endif
    auto stamp = []() { return 0.; };
    bool supported = false;
#endif
    auto text = gpu_benchmark::dataset(kind, n);
    string_view view = text;
    vector<string_view> patterns;
    vector<vector<size_t>> expected;
    for (size_t i = 0; i < 8; i++) {
        auto p = i % 2 ? string_view("~~~~~~~~~~~~") : view.substr(i * (n - 12) / 8, 12);
        patterns.push_back(p);
        expected.emplace_back();
        for (size_t pos = view.find(p); pos != view.npos; pos = view.find(p, pos + 1))
            expected.back().push_back(pos);
    }
    vector<string_view> batch;
    vector<size_t> counts;
    for (size_t i = 0; i < 512; i++) {
        batch.push_back(patterns[i % 8]);
        counts.push_back(expected[i % 8].size());
    }
#ifdef GPU_RUN
    for (int rep = -1; rep < 3; rep++) {
        // Fresh tensor allocation is timed independently of steady-state reuse.
        e.pipelines.clear();
        e.pool.trim();
        e.allocation = 0;
        {
            auto start = Timer::now();
            double stamp0 = stamp();
            Index fresh(text, 256, *ctx);
            if (rep >= 0) {
                times["fresh_build"].add(elapsed(start), supported ? stamp() - stamp0 : -1);
                times["allocation"].add(e.allocation);
            }
        }
    }
#endif
    for (int rep = -1; rep < 3; rep++) {
        auto measure = [&](string op, size_t count, auto fn) {
            double before = stamp();
            auto start = Timer::now();
            auto value = fn();
            double wall = elapsed(start);
            if (rep >= 0) {
                auto &s = times[op];
                s.batch = count;
                s.add(wall, supported && stamp() > before ? stamp() - before : -1);
            }
            return value;
        };
#ifdef GPU_RUN
        e.allocation = e.upload = e.download = 0;
        auto idx = measure("build", 0, [&] { return make_unique<Index>(text, 256, *ctx); });
        if (rep >= 0) {
            for (auto &[key, t] : e.stages)
                times[key].add(t.first, supported ? t.second : -1);
            times["upload"].add(e.upload);
            times["download"].add(e.download);
        }
        auto runs = measure("rle", 0, [&] { return idx->rle(); });
        if (rep >= 0)
            times["build+rle"].add(times["build"].wall.back() + times["rle"].wall.back(),
                                   supported ? times["build"].gpu.back() + times["rle"].gpu.back()
                                             : -1);
        size_t pos = 0;
        for (auto r : runs) {
            if (!r.length || pos + r.length > n + 1)
                throw runtime_error("Invalid RLE");
            pos += r.length;
        }
        if (pos != n + 1)
            throw runtime_error("RLE length");
#else
        auto idx = measure("build", 0, [&] { return make_unique<Index>(text, 256); });
#endif
        if (measure("count", 1, [&] { return idx->count(patterns[0]); }) != counts[0] ||
            measure("locate", 1, [&] { return idx->locate(patterns[0]); }) != expected[0] ||
            measure("count_many", batch.size(), [&] { return idx->count_many(batch); }) != counts ||
            measure("locate_many", patterns.size(), [&] { return idx->locate_many(patterns); }) !=
                expected)
            throw runtime_error("Query mismatch");
#ifdef GPU_RUN
        times["build"].path = idx->construction_path();
        times["locate_many"].path = idx->path();
        times["count_many"].path = "gpu";
        times["count"].path = times["locate"].path = opts.version != Version::V1 ? "gpu" : "host";
        peak = e.pool.peak;
#endif
    }
    cout << setprecision(10);
    for (auto &[op, s] : times) {
        cout << device << "," << driver << "," << threads << "," << op << "," << s.batch << ","
             << median(s.wall) << ",";
        if (!s.gpu.empty())
            cout << median(s.gpu);
        cout << "," << peak << "," << s.path << "\n";
    }
    return 0;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
