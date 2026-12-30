#include "fm_index_gpu/gpu_fm_index.hpp"
#include "fm_index/fm_index.hpp"
#include "fm_index/suffix_array.hpp"
#include <iostream>
#include <random>
using namespace fm_index_gpu;
using namespace std;
#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond))                                                                               \
            throw runtime_error(#cond);                                                            \
    } while (0)
template <class F> void invalid(F f) {
    try {
        f();
    } catch (const invalid_argument &) {
        return;
    }
    throw runtime_error("invalid_argument expected");
}
void compare(GpuContext ctx, const string &text, U p, U b = 256) {
    GpuFMIndex x(text, b, ctx);
    fm_index::FMIndex cpu(text, b);
    CHECK(x.period() == p);
    auto sa = fm_index::build_suffix_array(text);
    auto bwt = fm_index::build_bwt(text, sa);
    auto c = fm_index::build_c_table(bwt);
    CHECK(x.suffix_array() == vector<U>(sa.begin(), sa.end()));
    CHECK(x.bwt() == vector<U>(bwt.begin(), bwt.end()));
    CHECK(x.c_table() == vector<U>(c.begin(), c.end()));
    auto range = x.export_rows(text.size() / 2, min<size_t>(73, sa.size() - text.size() / 2));
    for (size_t i = 0; i < range.first.size(); i++) {
        CHECK(range.first[i] == sa[text.size() / 2 + i]);
        CHECK(range.second[i] == bwt[text.size() / 2 + i]);
    }
    size_t pos = 0;
    U prev = 999;
    for (auto r : x.rle()) {
        CHECK(prev != r.symbol && r.length && r.length <= sa.size() - pos);
        prev = r.symbol;
        for (U j = 0; j < r.length; j++)
            CHECK(bwt.at(pos++) == r.symbol);
    }
    CHECK(pos == sa.size());
    fm_index::CheckpointRank ref(bwt, b);
    for (U s : {0u, 1u, 98u, 256u, U(bwt[sa.size() / 2])}) {
        for (size_t end : {size_t(0), min<size_t>(b - 1, sa.size()), min<size_t>(b, sa.size()),
                           min<size_t>(b + 1, sa.size()), sa.size()}) {
            CHECK(x.rank_pair(s, end / 2, end) == ref.rank_pair(s, end / 2, end));
        }
        CHECK(x.rank(s, sa.size()) == ref.rank(s, sa.size()));
    }
    Patterns q = {"a", "ana", "aa", "not-present", string_view("\0", 1), string_view("\xff", 1),
                  "aa"};
    if (!text.empty()) {
        q.push_back(string_view(text).substr(0, 1));
        q.push_back(string_view(text).substr(text.size() / 2, 7));
    }
    CHECK(x.count_many(q) == cpu.count_many(q));
    CHECK(x.locate_many(q) == cpu.locate_many(q));
    for (auto pattern : q) {
        auto expected = cpu.locate(pattern);
        CHECK(x.count(pattern) == expected.size());
        CHECK(x.locate(pattern) == expected);
        if (p) {
            size_t start = expected.size() / 2, amount = min<size_t>(19, expected.size() - start);
            CHECK(x.locate_slice(pattern, start, amount) ==
                  Positions(expected.begin() + start, expected.begin() + start + amount));
        }
    }
}
int main() try {
    for (bool host : {false, true})
        for (U width : {128, 256}) {
            Options opt;
            opt.version = Version::V3;
            opt.width = width;
            opt.host = host;
            opt.max_groups = 13;
            opt.segment_bytes = (host && width == 128) ? 1021 : 65536;
            GpuContext ctx(opt);
            GpuFMIndex a("banana", 2, ctx);
            invalid([&] { GpuFMIndex("", 0, ctx); });
            invalid([&] { a.count(""); });
            invalid([&] { a.locate(""); });
            invalid([&] { a.locate_many({"a", ""}); });
            invalid([&] { a.count_many({"", "b"}); });
            CHECK(a.count_many({}).empty() && a.locate_many({}).empty());
            compare(ctx, "", 0);
            compare(ctx, "banana", 0, 1);
            compare(ctx, string("\0\xff\0", 3), 0);
            string bytes;
            for (int j = 0; j < 256; j++)
                bytes += char(j);
            compare(ctx, bytes, 0, 64);
            mt19937 gen(617);
            for (U p : {1, 2, 12, 25, 221, 1024, 1025}) {
                string unit(p, 'a');
                if (p > 1)
                    unit.back() = char(255);
                if (p >= 12)
                    unit[3] = 0;
                string s;
                while (s.size() < 5127)
                    s += unit;
                s.resize(5127);
                compare(ctx, s, p <= 1024 ? p : 0, 128);
                if (p == 25) {
                    for (U j : {0, 2563, 5126}) {
                        auto copy = s;
                        copy[j] = '!';
                        compare(ctx, copy, 0);
                    }
                    opt.detect_period = false;
                    compare(GpuContext(opt), s, 0, 512);
                }
            }
            string s(17003, 0);
            for (auto &c : s)
                c = char(gen() % 8);
            // Isolated long ties force several sparse refinements.
            s.replace(11000, 250, s.substr(2500, 250));
            compare(ctx, s, 0);
            CHECK(a.count("ana") == 2);
        }
    return 0;
} catch (const Unavailable &e) {
    cerr << e.what();
    return 77;
} catch (const exception &e) {
    cerr << e.what();
    return 1;
}
