#include "internal.hpp"
#include <cstring>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace fm_index_gpu {
static void checkHost(uint64_t bytes) {
#ifdef _WIN32
    MEMORYSTATUSEX info{};
    info.dwLength = sizeof(info);
    if (!GlobalMemoryStatusEx(&info) || bytes > info.ullAvailPhys / 4 * 3)
        throw length_error("Host RAM budget exceeded");
#else
    (void)bytes;
#endif
}
bool IndexData::implicit(string_view text) {
    if (!e.opt.segment_bytes)
        throw invalid_argument("Zero segment");
    if (!e.opt.detect_period || n < 4097)
        return false;
    auto ctrl = e.buf("v3Control", 3, true), probe = e.buf("probe", 512, true);
    pack(ptr(probe), text.substr(0, 2048));
    e.sync({probe}, true);
    e.dispatch("clear", {ctrl}, 1, 3);
    e.dispatch("v2_period", {probe, ctrl}, 1024, 2048);
    e.sync({ctrl}, false);
    U p = UINT32_MAX - ptr(ctrl)[0];
    if (p > 1024)
        return false;
    // Each chunk owns a disjoint set of comparisons and reads p preceding bytes.
    U chunk = min({e.opt.segment_bytes, e.limit / 4, 64u << 20, n - 1});
    auto part = e.buf("verify", divup(chunk + p, 4), true);
    for (U start = p; start < n - 1;) {
        U len = min(chunk, n - 1 - start);
        auto input = text.substr(start - p, len + p);
#if defined(_WIN32) || (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
        memcpy(ptr(part), input.data(), input.size());
#else
        pack(ptr(part), input);
#endif
        e.sync({part}, true);
        e.dispatch("v3_verify", {part, ctrl}, e.blocks(len), len + p, p);
        e.flush();
        start += len;
    }
    e.sync({ctrl}, false);
    if (ptr(ctrl)[1])
        return false;
    period = p;
    U small = 2 * p;
    auto words = e.buf("tailWords", divup(small, 4), true);
    pack(ptr(words), text.substr(n - small));
    e.sync({words}, true);
    auto tail = e.buf("tail", small), offsets = e.buf("weights", small);
    // Packed tail starts at zero. Its final byte is handled separately as the sentinel.
    doubling(words, tail, small, 256);
    e.dispatch("v2_weights", {tail, offsets}, e.blocks(small), small, p, 0, n);
    e.scan(offsets, offsets, small);
    sa = output("groups", 3 * small);
    bwt = output("runs", 3 * (small + 1));
    e.dispatch("v3_runs", {probe, tail, offsets, sa, bwt, ctrl}, 1, n, p, 0, small);
    e.sync({ctrl}, false);
    runCount = ptr(ctrl)[0];
    if (!runCount || runCount > small + 1 || ptr(ctrl)[1] != n)
        throw runtime_error("Implicit RLE invariant");
    c = output("c", 257);
    columns = output("columns", 514);
    table = output("table", 3 * runCount);
    auto counts = e.buf("counts", 257);
    e.dispatch("v3_directory", {bwt, counts, columns, table}, e.blocks(257), runCount);
    e.scan(counts, c, 257);
    construction = "v3 implicit " + to_string(p);
    return true;
}
U GpuFMIndex::period() const { return d->period; }
pair<vector<U>, vector<U>> GpuFMIndex::export_rows(size_t first, size_t length) const {
    if (first > d->n || length > d->n - first)
        throw out_of_range("Row range");
    checkHost(length * 8);
    auto &e = d->e;
    U cap = U(min<size_t>(length, min(e.opt.segment_bytes / 4 + 1, 1u << 20)));
    pair<vector<U>, vector<U>> result;
    result.first.resize(length);
    result.second.resize(length);
    if (!length)
        return result;
    auto a = e.buf("segmentSA", cap, true), b = e.buf("segmentBWT", cap, true);
    for (U i = 0; i < length;) {
        U len = min(cap, U(length) - i);
        if (d->period)
            e.dispatch("v3_export", {d->sa, d->bwt, a, b}, e.blocks(len), len, d->runCount,
                       U(first + i), 2 * d->period, d->period);
        else
            e.dispatch("v3_full", {d->sa, d->bwt, a, b}, e.blocks(len), len, U(first + i));
        e.sync({a, b}, false);
        copy_n(ptr(a), len, result.first.data() + i);
        copy_n(ptr(b), len, result.second.data() + i);
        i += len;
    }
    return result;
}
Positions GpuFMIndex::locate_slice(string_view pattern, size_t first, size_t count) const {
    if (!d->period)
        throw logic_error("Slice requires implicit SA");
    if (pattern.empty())
        throw invalid_argument("Empty pattern");
    auto &e = d->e;
    if (pattern.size() > e.limit)
        throw length_error("Pattern too long");
    auto words = e.buf("singleWords", divup(U(pattern.size()), 4), true),
         meta = e.buf("singleMeta", 2, true), out = e.buf("singleResult", 2, true);
    pack(ptr(words), pattern);
    ptr(meta)[0] = 0;
    ptr(meta)[1] = U(pattern.size());
    e.sync({words, meta}, true);
    e.dispatch("v3_query", {words, meta, d->c, d->columns, d->table, out}, 1, 1, 0, 1, d->n);
    e.sync({out}, false);
    if (first > *ptr(out) || count > *ptr(out) - first)
        throw out_of_range("Hit range");
    if (count > e.opt.max_hits)
        throw length_error("Hit budget");
    if (!count)
        return {};
    checkHost(count * 8);
    U size = e.check(count);
    auto hits = e.buf("slice", size, true);
    e.dispatch("v3_slice", {d->sa, out, hits}, e.blocks(size), size, d->period, U(first),
               2 * d->period, d->n);
    e.sync({hits}, false);
    return {ptr(hits), ptr(hits) + size};
}
} // namespace fm_index_gpu
