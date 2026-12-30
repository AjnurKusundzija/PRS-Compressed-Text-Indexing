#include "internal.hpp"
namespace fm_index_gpu {
pair<size_t, size_t> IndexData::rankV2(U s, U l, U r) {
    auto out = e.buf("rankResult", 2, true);
    if (period)
        e.dispatch("v3_rank", {columns, table, out}, 1, l, b, r, s);
    else
        e.dispatch("v2_rank", {c, columns, table, bwt, out}, 2, l, b, r, s, rows);
    e.sync({out}, false);
    path = "gpu rank";
    return {ptr(out)[0], ptr(out)[1]};
}
Positions IndexData::queryV2(const Patterns &patterns, vector<Positions> *hits) {
    for (auto p : patterns)
        if (p.empty())
            throw invalid_argument("Empty pattern");
    path = patterns.empty() ? "empty" : hits ? "gpu gather+gpu sort" : "gpu count";
    Positions sizes;
    sizes.reserve(patterns.size());
    if (hits)
        hits->resize(patterns.size());
    size_t remaining = e.opt.max_hits;
    for (size_t first = 0; first < patterns.size();) {
        U count = 0, bytes = 0;
        while (count < 65536 && first + count < patterns.size()) {
            size_t len = patterns[first + count].size();
            if (len > e.limit)
                throw length_error("Pattern too long");
            if (count && uint64_t(bytes) + len > min<U>(1 << 24, e.limit))
                break;
            bytes += U(len);
            ++count;
        }
        // Keep small control transfers separate from large batch transfers.
        string bucket = count == 1 ? "single" : "batch";
        auto words = e.buf(bucket + "Words", divup(bytes, 4), true),
             meta = e.buf(bucket + "Meta", 2 * count, true),
             out = e.buf(bucket + "Result", 2 * count, true);
        U offset = 0;
        for (U i = 0; i < count; ++i) {
            auto p = patterns[first + i];
            pack(ptr(words), p, offset);
            ptr(meta)[2 * i] = offset;
            ptr(meta)[2 * i + 1] = U(p.size());
            offset += U(p.size());
        }
        e.sync({words, meta}, true);
        if (period)
            e.dispatch("v3_query", {words, meta, c, columns, table, out}, e.blocks(count), count, 0,
                       hits ? 1 : 0, n);
        else
            e.dispatch("v2_query", {words, meta, columns, table, bwt, out}, count, count, b,
                       hits ? 1 : 0, n, rows);
        Buffer offsets;
        if (hits) {
            offsets = e.buf("offsets", count);
            e.scan(out, offsets, count);
        }
        e.sync({out}, false);
        size_t total = 0;
        for (U i = 0; i < count; ++i) {
            U length = ptr(out)[i];
            if (length > n)
                throw runtime_error("Invalid GPU result length");
            if (hits) {
                if (length > remaining)
                    throw length_error("Batch exceeds hit budget");
                remaining -= length;
                total += length;
            }
            sizes.push_back(length);
        }
        if (total) {
            U size = e.check(total), blocks = e.blocks(size);
            auto owners = e.buf("flags", size), tmp = e.buf("tmp", size),
                 sorted = e.buf(bucket + "Hits", size, true);
            // Choose the initial destination so the final pass always writes to I/O.
            Buffer a = sorted, z = tmp;
            for (U run = e.opt.width; run < size; run *= 2)
                swap(a, z);
            if (period)
                e.dispatch("v3_gather", {sa, out, offsets, owners, a}, blocks, size, count, 0,
                           period * 2, period);
            else
                e.dispatch("v2_gather", {sa, out, offsets, owners, a}, blocks, size, count);
            for (U run = e.opt.width; run < size; run *= 2) {
                e.dispatch("v2_merge", {a, owners, offsets, out, z}, blocks, size, run);
                swap(a, z);
            }
            e.sync({sorted}, false);
            auto data = ptr(sorted);
            for (U i = 0; i < count; ++i) {
                size_t len = sizes[first + i];
                (*hits)[first + i].assign(data, data + len);
                data += len;
            }
        }
        first += count;
    }
    return sizes;
}
} // namespace fm_index_gpu
