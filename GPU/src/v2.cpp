#include "internal.hpp"
namespace fm_index_gpu {
string GpuFMIndex::construction_path() const { return d->construction; }

void IndexData::suffixV2(Buffer words) {
    sa = output("sa", n);
    // The first two windows suffice to nominate the shortest candidate.
    // Verify the entire input in parallel before reducing the problem.
    U bound = 256;
    U window = min<U>(1024, (n - 1) / 4);
    if (!v3() && n >= 4097) {
        auto ctrl = e.buf("v2ctrl", 3, true);
        e.dispatch("clear", {ctrl}, 1, 3);
        e.dispatch("v2_period", {words, ctrl}, window, window * 2);
        e.dispatch("v2_verify", {words, ctrl}, e.blocks(n - 1), n - 1);
        e.sync({ctrl}, false);
        if (!ptr(ctrl)[2])
            bound = 255;
        U period = UINT32_MAX - ptr(ctrl)[0];
        if (period <= window && ptr(ctrl)[1] == 0) {
            U small = 2 * period;
            auto tail = e.buf("tail", small), offsets = e.buf("weights", small);
            doubling(words, tail, small, bound);
            // Retain all short suffixes and one representative per rotation.
            // Longer suffixes of that rotation follow in increasing length.
            e.dispatch("v2_weights", {tail, offsets}, e.blocks(small), small, period, 0, n);
            e.scan(offsets, offsets, small);
            e.dispatch("v2_expand", {tail, offsets, sa}, e.blocks(n), n, period, 0, small);
            construction = "v2 periodic " + to_string(period);
            return;
        }
    }
    doubling(words, sa, n, bound);
    if (v3())
        construction.replace(0, 2, "v3");
}
void IndexData::doubling(Buffer words, Buffer result, U len, U bound) {
    if (len <= 1025) {
        e.dispatch("v2_local", {words, result}, 1, len, period ? 0 : n - len);
        construction = "v2 local";
        return;
    }
    U g = e.blocks(len);
    auto order = result, tmp = e.buf("tmp", len), rank = e.buf("rank", len),
         next = e.buf("next", len), flags = e.buf("flags", len), prefix = e.buf("prefix", len),
         ctrl = e.buf("v2ctrl", 3, true), heads = e.buf("heads", max(1u, len / (v3() ? 4 : 8)));
    if (v3() && !period && len >= 4097) {
        e.dispatch("clear", {ctrl}, 1, 3);
        e.dispatch("v3_init", {words, order, rank, ctrl}, g, len);
        e.sync({ctrl}, false);
        if (!ptr(ctrl)[2])
            bound = 255;
    } else
        e.dispatch("v2_init", {words, order, rank}, g, len, period ? 0 : n - len);
    U segments = 0;
    construction = "v2 shifted";
    for (U k = 1; k < len;) {
        if (v3() && segments && len - 1 - bound <= len / 64) {
            construction = "v2 active";
            e.dispatch("clear", {ctrl}, 1, 3);
            e.dispatch("v3_active", {order, rank, heads, prefix, flags, ctrl}, segments, len, k);
            e.dispatch("v3_apply", {order, rank, heads, prefix}, segments, len);
            e.sync({ctrl}, false);
            segments = ptr(ctrl)[1];
            if (!segments)
                break;
            if (k >= len - k)
                throw runtime_error("Active suffix classes failed to converge");
            swap(heads, flags);
            k *= 2;
            continue;
        }
        if (segments) {
            e.dispatch("v2_segment", {order, rank, heads, flags}, segments, len, k);
            construction = "v2 segmented";
        } else {
            if (k > 1) {
                e.dispatch("v2_shift", {order, tmp}, g, len, k);
                swap(order, tmp);
            }
            // Only the first round needs a second-component radix pass.
            for (U offset = k == 1 ? k : 0;; offset = 0) {
                for (U bit = 0; bit < 32 && (bound >> bit); bit += 8) {
                    e.radix(order, rank, tmp, len, offset, bit);
                    swap(order, tmp);
                }
                if (!offset)
                    break;
            }
        }
        e.dispatch("sa_mark_rank", {order, rank, flags}, g, len, k);
        e.scan(flags, prefix, len);
        e.dispatch("clear", {ctrl}, 1, 3);
        e.dispatch(v3() ? "v3_classes" : "v2_classes", {order, flags, prefix, next, ctrl, heads}, g,
                   len);
        e.sync({ctrl}, false);
        bound = ptr(ctrl)[0];
        if (bound == len - 1)
            break;
        if (k >= len - k)
            throw runtime_error("V2 suffix ranks failed to converge");
        segments = ptr(ctrl)[2] ? 0 : ptr(ctrl)[1];
        if (v3() && ptr(ctrl)[2])
            bound = len - 1;
        k *= 2;
        swap(rank, next);
    }
    if (order != result)
        e.dispatch("v2_copy", {order, result}, g, len);
}
} // namespace fm_index_gpu
