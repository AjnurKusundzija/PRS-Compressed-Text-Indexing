#include "../benchmarks/dataset.hpp"
#include "fm_index_gpu/gpu_fm_index.hpp"
#include "fm_index/fm_index.hpp"
#include "fm_index/suffix_array.hpp"
#include <iostream>
#include <random>
using namespace std;
using namespace fm_index_gpu;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x))                                                                                  \
            throw runtime_error(#x);                                                               \
    } while (0)
template <class Error, class F> void rejects(F f) {
    try {
        f();
    } catch (const Error &) {
        return;
    }
    throw runtime_error("Expected rejection");
}
void check(GpuContext ctx, const string &text, U b, string expected = "", bool batch = false) {
    GpuFMIndex gpu(text, b, ctx);
    fm_index::FMIndex cpu(text, b);
    const auto sa = fm_index::build_suffix_array(text);
    auto bwt = fm_index::build_bwt(text, sa);
    auto c = fm_index::build_c_table(bwt);
    if (!expected.empty())
        CHECK(gpu.construction_path() == expected);
    CHECK(gpu.size() == text.size() && gpu.checkpoint_spacing() == b);
    CHECK(gpu.suffix_array() == vector<U>(sa.begin(), sa.end()));
    CHECK(gpu.bwt() == vector<U>(bwt.begin(), bwt.end()));
    CHECK(gpu.c_table() == vector<U>(c.begin(), c.end()));
    vector<U> expanded;
    for (auto r : gpu.rle()) {
        CHECK(r.length && r.length <= bwt.size());
        expanded.insert(expanded.end(), r.length, r.symbol);
    }
    CHECK(expanded == gpu.bwt());
    fm_index::CheckpointRank rank(bwt, b);
    for (U s : {0u, 1u, 98u, 256u, U(bwt.back())}) {
        for (size_t end : {size_t(0), min(size_t(b), bwt.size()), bwt.size()})
            CHECK(gpu.rank_pair(s, end / 2, end) == rank.rank_pair(s, end / 2, end));
    }
    CHECK(gpu.rank(0, bwt.size()) == 1);
    Patterns base = {"a",
                     "xyz",
                     "aba",
                     "a",
                     string_view("\0\xff", 2),
                     string_view("\xff", 1),
                     string_view("\0", 1)};
    if (!text.empty())
        base.push_back(string_view(text).substr(text.size() / 3, 7));
    for (auto p : base) {
        CHECK(gpu.count(p) == cpu.count(p));
        CHECK(gpu.locate(p) == cpu.locate(p));
        CHECK(gpu.path() == "gpu gather+gpu sort");
    }
    for (U len : {0, 1, 17, 511, 512, 513}) {
        if (!batch && len != 17)
            continue;
        Patterns ps;
        for (U i = 0; i < len; i++)
            ps.push_back(base[i % base.size()]);
        CHECK(gpu.count_many(ps) == cpu.count_many(ps));
        CHECK(gpu.locate_many(ps) == cpu.locate_many(ps));
    }
}
#ifdef NDEBUG
// Validate the exact benchmark datasets outside the measured sections.
static void verifyLargeDatasets() {
    Options opt;
    opt.width = 256;
    opt.version = Version::V2;
    GpuContext ctx(opt);
    for (const string kind : {"random", "natural", "repetitive"}) {
        auto text = gpu_benchmark::dataset(kind, 10u << 20);
        GpuFMIndex gpu(text, 256, ctx);
        auto sa = fm_index::build_suffix_array(text);
        auto bwt = fm_index::build_bwt(text, sa);
        auto c = fm_index::build_c_table(bwt);
        CHECK(gpu.suffix_array() == vector<U>(sa.begin(), sa.end()));
        CHECK(gpu.bwt() == vector<U>(bwt.begin(), bwt.end()));
        CHECK(gpu.c_table() == vector<U>(c.begin(), c.end()));
        size_t pos = 0;
        for (auto run : gpu.rle()) {
            CHECK(run.length && run.length <= bwt.size() - pos);
            for (U i = 0; i < run.length; ++i)
                CHECK(run.symbol == bwt[pos++]);
        }
        CHECK(pos == bwt.size());
        cerr << kind << " 10 MiB verified " << gpu.construction_path() << '\n';
    }
}
#endif
int main() try {
#ifdef NDEBUG
    verifyLargeDatasets();
#endif
    for (bool host : {false, true})
        for (U width : {128, 256}) {
            Options opt;
            opt.host = host;
            opt.width = width;
            opt.version = Version::V2;
            opt.max_groups = 31;
            opt.max_hits = 4000000;
            GpuContext ctx(opt);
            rejects<invalid_argument>([&] { GpuFMIndex("", 0, ctx); });
            GpuFMIndex a("banana", 2, ctx);
            rejects<invalid_argument>([&] { a.count(""); });
            rejects<invalid_argument>([&] { a.locate(""); });
            rejects<invalid_argument>([&] { a.count_many({"a", ""}); });
            rejects<invalid_argument>([&] { a.locate_many({"", "b"}); });
            rejects<out_of_range>([&] { a.rank_pair(3, 5, 1); });
            mt19937 gen(742);
            string bytes;
            for (int i = 0; i < 256; i++)
                bytes += char(i);
            check(ctx, "", 256);
            check(ctx, "x", 1);
            check(ctx, "xx", 1);
            check(ctx, string(1024, 'c'), 256);
            check(ctx, "banana", 64, "", true);
            check(ctx, bytes, 1, "", true);
            check(ctx, string("a\0\xff", 3), 512);
            for (int rep = 0; rep < 2; rep++) {
                string x(4097, 'a');
                check(ctx, x, 128, "v2 periodic 1", true);
                string repeated;
                while (repeated.size() < 8511)
                    repeated += "aabaaba";
                repeated.resize(8511);
                check(ctx, repeated, 256, "v2 periodic 7");
                repeated[8000] = 'z';
                check(ctx, repeated, 512);
                for (U n :
                     {127, 128, 129, 255, 256, 257, 511, 512, 513, 1023, 1024, 1025, 2047, 8193}) {
                    string s(n, 0);
                    for (auto &c : s)
                        c = char(gen() % (rep ? 256 : 4));
                    check(ctx, s, rep ? 64 : 128);
                }
            }
            CHECK(a.count("ana") == 2);
            if (!host && width == 256) {
                // Largest supported period, partial last cycle and the full byte alphabet.
                string unit(1024, ' ');
                for (auto &c : unit)
                    c = char(gen() % 256);
                string periodic = unit + unit + unit + unit + unit.substr(0, 255);
                check(ctx, periodic, 256, "v2 periodic 1024");
                periodic.back() ^= 1;
                check(ctx, periodic, 256);
                string binary(66017, ' ');
                for (auto &c : binary)
                    c = char(gen() % 256);
                check(ctx, binary, 512);
                Patterns chunked(65537, "na");
                chunked[65535] = "unmatched";
                chunked.back() = "b";
                fm_index::FMIndex ref("banana", 2);
                CHECK(a.count_many(chunked) == ref.count_many(chunked));
                CHECK(a.locate_many(chunked) == ref.locate_many(chunked));
            }
            if (host && width == 256) {
                GpuFMIndex large(string(2049, 'a'), 256, ctx);
                auto matches = large.locate_many(Patterns(513, "a"));
                for (auto &hits : matches) {
                    CHECK(hits.size() == 2049);
                    for (size_t i = 0; i < hits.size(); i++)
                        CHECK(hits[i] == i);
                }
                rejects<length_error>([&] { large.locate_many(Patterns(2000, "a")); });
            }
        }
    return 0;
} catch (const Unavailable &ex) {
    cerr << ex.what();
    return 77;
} catch (const exception &ex) {
    cerr << ex.what();
    return 1;
}
