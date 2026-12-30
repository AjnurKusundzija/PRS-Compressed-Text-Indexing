#include "internal.hpp"
namespace fm_index_gpu {
void Engine::scan(Buffer a, Buffer b, U n, U depth) {
    if (!n)
        return;
    U g = blocks(n);
    auto totals = buf("scan" + to_string(depth), g);
    dispatch(depth ? "scan_offsets" : "scan_block", {a, b, totals}, g, n);
    if (g > 1) {
        scan(totals, totals, g, depth + 1);
        dispatch("add_offsets", {b, totals}, g, n);
    }
}
void Engine::radix(Buffer sa, Buffer rank, Buffer dst, U n, U k, U shift) {
    if (!n)
        return;
    U g = blocks(n), len = check(256ull * g);
    auto hist = buf("hist", len);
    dispatch("histogram", {sa, rank, hist}, g, n, k, shift, g);
    // Digit-major scan includes the base of each bin.
    scan(hist, hist, len);
    dispatch("scatter", {sa, rank, hist, dst}, g, n, k, shift, g);
}
void IndexData::suffix(Buffer words) {
    U g = e.blocks(n);
    sa = output("sa", n);
    auto rank = e.buf("rank", n), next = e.buf("next", n), tmp = e.buf("tmp", n),
         flags = e.buf("flags", n), prefix = e.buf("prefix", n), last = e.buf("last", 1, true);
    e.dispatch("init", {words, sa, rank}, g, n);
    U bound = 256;
    for (U k = 1; k < n;) {
        for (U offset : {k, 0u}) {
            for (U shift = 0; shift < 32 && (bound >> shift); shift += 8) {
                e.radix(sa, rank, tmp, n, offset, shift);
                swap(sa, tmp);
            }
        }
        e.dispatch("sa_mark_rank", {sa, rank, flags}, g, n, k);
        e.scan(flags, prefix, n);
        e.dispatch("sa_scatter_rank", {sa, flags, prefix, next, last}, g, n);
        e.sync({last}, false);
        bound = *ptr(last);
        if (bound == n - 1)
            break;
        if (k >= n - k)
            throw runtime_error("Suffix ranks failed to converge");
        k *= 2;
        swap(rank, next);
    }
}
} // namespace fm_index_gpu
