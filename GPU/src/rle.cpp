#include "internal.hpp"
namespace fm_index_gpu {
vector<Run> GpuFMIndex::rle() const {
    if (d->period) {
        auto data = d->read(d->bwt, 3 * d->runCount);
        vector<Run> result;
        for (U i = 0; i < d->runCount; i++)
            result.push_back({data[3 * i], data[3 * i + 2]});
        return result;
    }
    auto &e = d->e;
    U n = d->n, g = e.blocks(n);
    auto flags = e.buf("flags", n), prefix = e.buf("prefix", n), starts = e.buf("tmp", n),
         heads = e.buf("rank", n), runs = e.buf("last", 1, true);
    e.dispatch("rle_flags", {d->bwt, flags}, g, n);
    e.scan(flags, prefix, n);
    e.dispatch("rle_scatter", {d->bwt, flags, prefix, heads, starts, runs}, g, n);
    e.sync({runs}, false);
    U count = *ptr(runs);
    if (!count || count > n)
        throw runtime_error("Invalid run count");
    auto symbols = e.buf("symbols", count, true), lengths = e.buf("lengths", count, true);
    e.dispatch("rle_lengths", {starts, lengths, heads, symbols}, e.blocks(count), count, n);
    e.sync({symbols, lengths}, false);
    vector<Run> result(count);
    for (U i = 0; i < count; i++)
        result[i] = {ptr(symbols)[i], ptr(lengths)[i]};
    return result;
}
} // namespace fm_index_gpu
