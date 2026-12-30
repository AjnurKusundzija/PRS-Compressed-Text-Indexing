#include <windows.h>
#include "dataset.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <numeric>
#include <memory>
#include <random>
#include <iomanip>
#include <vector>
#ifdef GPU_RUN
#include "internal.hpp"
using namespace fm_index_gpu;
using Index = GpuFMIndex;
#else
#include "fm_index/fm_index.hpp"
using Index = fm_index::FMIndex;
#endif

using namespace std;
using Timer = chrono::steady_clock;
double since(Timer::time_point t) {
    return chrono::duration<double, milli>(Timer::now() - t).count();
}
void require(bool ok, const char *why) {
    if (!ok)
        throw runtime_error(why);
}
string generate(string kind, size_t n) {
    if (kind == "almost") {
        auto s = gpu_benchmark::dataset("repetitive", n);
        s[n / 2] = '!';
        return s;
    }
    if (kind == "corpus") {
        string s;
        s.reserve(n);
        mt19937 gen(71);
        constexpr string_view words[] = {
            "suffix",  "search", "index",  "vector", "parallel", "marker",  "interval", "compute",
            "sorting", "data",   "forest", "river",  "school",   "morning", "road",     "light"};
        while (s.size() < n) {
            s += words[gen() % 16];
            s += " ";
        }
        s.resize(n);
        return s;
    }
    require(kind == "random" || kind == "natural" || kind == "repetitive", "unknown dataset");
    return gpu_benchmark::dataset(kind, n);
}
#ifdef GPU_RUN
void validatePeriodic(Index &index, const string &text, const vector<Run> &runs) {
    const size_t n = text.size(), p = index.period();
    require(p && n >= 2 * p && index.size() == n, "period/size");
    // Independently compare literal suffix views of the last two cycles.
    vector<size_t> reps(2 * p);
    iota(reps.begin(), reps.end(), n + 1 - 2 * p);
    string_view view = text;
    sort(reps.begin(), reps.end(),
         [&](size_t a, size_t b) { return view.substr(a) < view.substr(b); });
    array<size_t, 257> freq{}, seen{};
    freq[0] = 1;
    for (unsigned char c : text)
        ++freq[c + 1];
    auto C = index.c_table();
    size_t sum = 0;
    for (size_t i = 0; i < 257; i++) {
        require(C[i] == sum, "C");
        sum += freq[i];
    }
    size_t group = 0, x = reps[0], r = 0, left = runs.at(0).length;
    vector<size_t> samples{0, n};
    mt19937 gen(23);
    for (int j = 0; j < 64; j++)
        samples.push_back(gen() % (n + 1));
    size_t row = 0;
    for (auto pos : reps) {
        samples.push_back(row);
        row += pos <= n - p ? 1 + pos / p : 1;
        samples.push_back(row - 1);
    }
    require(row == n + 1, "group length");
    sort(samples.begin(), samples.end());
    size_t next = 0;
    for (size_t first = 0; first <= n;) {
        auto [a, b] = index.export_rows(first, min<size_t>(1 << 20, n + 1 - first));
        for (size_t i = 0; i < a.size(); i++) {
            unsigned sym = x ? 1 + static_cast<unsigned char>(text[x - 1]) : 0;
            if (a[i] != x || b[i] != sym) {
                cerr << "row " << first + i << " expected " << x << " " << sym << " got " << a[i]
                     << " " << b[i] << endl;
                throw runtime_error("SA or BWT mismatch");
            }
            require(r < runs.size() && runs[r].symbol == sym && left, "RLE mismatch");
            while (next < samples.size() && samples[next] == first + i) {
                auto pair = index.rank_pair(sym, first + i, first + i + 1);
                require(pair.first == seen[sym] && pair.second == seen[sym] + 1, "rank mismatch");
                ++next;
            }
            ++seen[sym];
            if (--left == 0 && ++r < runs.size())
                left = runs[r].length;
            if (reps[group] <= n - p && x >= p)
                x -= p;
            else if (++group < reps.size())
                x = reps[group];
        }
        first += a.size();
    }
    require(group == reps.size() && seen == freq && r == runs.size() && next == samples.size(),
            "coverage mismatch");
    cerr << "verified rows=" << n + 1 << " rank_pairs=" << next << " runs=" << r << " period=" << p
         << endl;
}
#endif
int main(int argc, char **argv) try {
    require(argc >= 5, "backend --file path | --data kind bytes [mode width device]");
    string backend = argv[1], flag = argv[2], arg = argv[3];
    bool file = flag == "--file";
    require(file || flag == "--data", "input type");
    ifstream f;
    if (file) {
        f.open(arg, ios::binary | ios::ate);
        require(bool(f), "input open");
    }
    size_t n = file ? size_t(f.tellg()) : stoull(argv[4]);
    if (n < 12 || n > UINT32_MAX / 2)
        throw length_error("unsupported input size");
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof(mem);
    require(GlobalMemoryStatusEx(&mem), "RAM query");
    cout << unitbuf << setprecision(12);
    cerr << "available RAM=" << mem.ullAvailPhys << " n=" << n << endl;
    auto start = Timer::now();
#ifdef GPU_RUN
    int i = file ? 4 : 5;
    require(argc >= i + 3, "mode width device");
    string mode = argv[i];
    require(mode == "eHost" || mode == "eDevice", "mode");
    Options opt;
    opt.host = mode == "eHost";
    opt.width = stoul(argv[i + 1]);
    opt.device = stoi(argv[i + 2]);
    require(backend == "v1" || backend == "v2" || backend == "v3", "version");
    opt.version = backend == "v1" ? Version::V1 : backend == "v2" ? Version::V2 : Version::V3;
    GpuContext ctx(opt);
    auto &e = *ctx.engine;
    auto gpu = [&]() { return e.gpu; };
    auto peak = [&]() { return e.pool.peak; };
    cout << "setup,0," << since(start) << ",," << ctx.device() << " " << ctx.driver() << ",0"
         << endl;
    if (n + 3 * min(n, size_t(64) << 20) > mem.ullAvailPhys * 3 / 4)
        throw length_error("host input and staging budget");
#else
    // SA-IS keeps the input, SA, LS, LMS map, LMS lists and recursive subproblem.
    if (22ull * n > mem.ullAvailPhys * 3 / 4)
        throw length_error("SA-IS estimate 22 bytes per byte exceeds 75 percent available RAM");
    auto gpu = []() { return 0.; };
    auto peak = [&]() { return 22ull * n; };
#endif
    start = Timer::now();
    string text;
    if (file) {
        text.resize(n);
        require(bool(f.seekg(0).read(text.data(), n)), "file read");
    } else
        text = generate(arg, n);
    cout << "input,0," << since(start) << ",,RAM," << peak() << endl;
    string pattern = text.substr(0, 12), absent(12, char(255));
    vector<string_view> batch(512, pattern);
    for (size_t j = 1; j < 512; j += 2)
        batch[j] = absent;
    size_t matches = 0, miss = 0;
    vector<size_t> positions;
    for (size_t j = text.find(pattern); j != string::npos; j = text.find(pattern, j + 1)) {
        if (matches < 2000000)
            positions.push_back(j);
        ++matches;
    }
    for (size_t j = text.find(absent); j != string::npos; j = text.find(absent, j + 1))
        ++miss;
    for (int rep = 0; rep <= 3; rep++) {
        string path = backend;
        auto emit = [&](string op, double wall, double stamp = -1) {
            cout << op << "," << rep << "," << wall << ",";
            if (stamp >= 0)
                cout << stamp;
            cout << "," << path << "," << peak() << endl;
        };
        auto measure = [&](string op, auto fn) {
            double prev = gpu();
            auto t = Timer::now();
            auto value = fn();
            double dt = since(t);
            emit(op, dt, gpu() > prev ? gpu() - prev : -1);
            return value;
        };
#ifdef GPU_RUN
        e.allocation = e.upload = e.download = 0;
        e.stages.clear();
        auto index = measure("build", [&] {
            auto x = make_unique<Index>(text, 256, ctx);
            path = x->construction_path();
            return x;
        });
        emit("allocation", e.allocation);
        emit("upload", e.upload);
        emit("download", e.download);
        for (auto &[name, t] : e.stages)
            emit(name, t.first, e.bits ? t.second : -1);
#else
        auto index = measure("build", [&] { return make_unique<Index>(text, 256); });
#endif
        require(measure("count", [&] { return index->count(pattern); }) == matches, "count");
        auto counts = measure("count_many", [&] { return index->count_many(batch); });
        for (size_t j = 0; j < 512; j++)
            require(counts.at(j) == (j % 2 ? miss : matches), "batch count");
        if (matches <= 2000000 && miss == 0) {
            require(measure("locate", [&] { return index->locate(pattern); }) == positions,
                    "locate");
            auto found = measure("locate_many", [&] {
                return index->locate_many({pattern, absent});
            });
            require(found[0] == positions && found[1].empty(), "locate_many");
        }
#ifdef GPU_RUN
        if (index->period() && matches > 2000000) {
            auto sample = measure("slice", [&] { return index->locate_slice(pattern, 0, 64); });
            require(equal(sample.begin(), sample.end(), positions.begin()), "slice");
            auto last = index->locate_slice(pattern, matches - 64, 64);
            size_t upper = text.size();
            for (size_t i = 64; i > 0; --i) {
                size_t j = text.rfind(pattern, upper);
                require(j != string::npos && last[i - 1] == j, "last slice");
                upper = j - 1;
            }
        }
        if (index->period() || n <= 10u << 20) {
            auto runs =
                measure(index->period() ? "read_runs" : "rle", [&] { return index->rle(); });
            uint64_t total = 0;
            for (auto run : runs)
                total += run.length;
            require(total == n + 1, "run total");
            if (index->period()) {
                auto rows = measure("export", [&] {
                    size_t j = 0;
                    while (j <= n) {
                        auto block = index->export_rows(j, min<size_t>(1 << 20, n + 1 - j));
                        j += block.first.size();
                    }
                    return j;
                });
                require(rows == n + 1, "export size");
                if (rep == 3)
                    validatePeriodic(*index, text, runs);
            }
        }
#endif
        cerr << "rep=" << rep << " OK matches=" << matches << endl;
    }
    return 0;
} catch (const length_error &ex) {
    cerr << "SKIP " << ex.what() << endl;
    return 77;
} catch (const exception &ex) {
    cerr << "ERROR " << ex.what() << endl;
    return 1;
}
