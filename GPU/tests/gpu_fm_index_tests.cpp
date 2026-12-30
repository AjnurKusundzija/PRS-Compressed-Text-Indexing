#include "fm_index_gpu/gpu_fm_index.hpp"
#include "fm_index/fm_index.hpp"
#include "fm_index/suffix_array.hpp"
#include <algorithm>
#include <random>
#include <iostream>
using namespace fm_index_gpu;
using namespace std;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw runtime_error(#x);                                                               \
    } while (0)
template <class F> void invalid(F fn) {
    try {
        fn();
    } catch (const invalid_argument &) {
        return;
    }
    throw runtime_error("Expected invalid_argument");
}
void verify(GpuContext ctx, const string &s, U b, bool batches) {
    GpuFMIndex gpu(s, b, ctx);
    fm_index::FMIndex cpu(s, b);
    CHECK(gpu.size() == s.size() && gpu.checkpoint_spacing() == b);
    auto sa = fm_index::build_suffix_array(s);
    auto bwt = fm_index::build_bwt(s, sa);
    auto c = fm_index::build_c_table(bwt);
    CHECK(gpu.suffix_array() == vector<U>(sa.begin(), sa.end()));
    CHECK(gpu.bwt() == vector<U>(bwt.begin(), bwt.end()));
    CHECK(gpu.c_table() == vector<U>(c.begin(), c.end()));
    fm_index::CheckpointRank ref(bwt, b);
    for (U j = 0; j <= 256; j++)
        for (U i = 0; i <= bwt.size(); i++) {
            CHECK(gpu.rank_pair(j, i / 2, i) == ref.rank_pair(j, i / 2, i));
        }
    vector<U> expanded;
    for (auto run : gpu.rle()) {
        CHECK(run.length && run.length <= bwt.size() &&
              (expanded.empty() || expanded.back() != run.symbol));
        expanded.insert(expanded.end(), run.length, run.symbol);
    }
    CHECK(expanded == gpu.bwt());
    Patterns patterns = {"a",
                         "ana",
                         "aa",
                         "xyz",
                         "a",
                         string_view("\0", 1),
                         string_view("\xff", 1),
                         string_view("\0\xff", 2)};
    if (!s.empty())
        patterns.push_back(string_view(s).substr(s.size() / 2, 5));
    for (auto p : patterns) {
        CHECK(cpu.count(p) == gpu.count(p));
        CHECK(cpu.locate(p) == gpu.locate(p));
    }
    for (U len : {0, 1, 9, 511, 512, 513}) {
        if (!batches && len != 9)
            continue;
        Patterns q;
        for (U i = 0; i < len; i++)
            q.push_back(patterns[i % patterns.size()]);
        CHECK(gpu.count_many(q) == cpu.count_many(q));
        CHECK(gpu.locate_many(q) == cpu.locate_many(q));
    }
    invalid([&] { gpu.count(""); });
    invalid([&] { gpu.locate(""); });
    invalid([&] { gpu.count_many({"a", ""}); });
    invalid([&] { gpu.locate_many({"", "x"}); });
}
int main() try {
    for (bool host : {false, true})
        for (U width : {128, 256}) {
            GpuContext ctx({host, width, -1, 65535, host ? 1u : 65536u});
            invalid([&] { GpuFMIndex("", 0, ctx); });
            GpuFMIndex first("banana", 2, ctx), second("aba", 3, ctx);
            CHECK(first.count("ana") == 2 && second.count("a") == 2);
            if (host && width == 128) {
                GpuFMIndex large(string(2049, 'x'), 256, ctx);
                auto matches = large.locate_many(Patterns(513, "x"));
                for (auto &hits : matches) {
                    CHECK(hits.size() == 2049);
                    for (size_t i = 0; i < hits.size(); ++i)
                        CHECK(hits[i] == i);
                }
                CHECK(large.path() == "gpu gather+host sort");
                bool rejected = false;
                try {
                    large.locate_many(Patterns(33000, "x"));
                } catch (const length_error &) {
                    rejected = true;
                }
                CHECK(rejected);
            }
            string bytes;
            for (U i = 0; i < 256; i++)
                bytes += char(i);
            mt19937 rng(71);
            for (int rep = 0; rep < 2; rep++) {
                verify(ctx, string(513, 'a'), 256, true);
                verify(ctx, bytes, 1, true);
                verify(ctx, "", 512, false);
                verify(ctx, "banana", 64, true);
                verify(ctx, string("a\0\xff", 3), 1, false);
                verify(ctx, "ababababababab", 128, false);
                for (U b : {1, 64, 128, 256, 512})
                    for (int delta : {-1, 0, 1}) {
                        string s(int(b) + delta, ' ');
                        for (char &c : s)
                            c = char(rng() % ((rep == 1) ? 256 : 5));
                        verify(ctx, s, b, false);
                    }
            }
        }
    return 0;
} catch (const Unavailable &e) {
    cerr << e.what();
    return 77;
} catch (const exception &e) {
    cerr << e.what();
    return 1;
}
