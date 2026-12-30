#include "internal.hpp"
namespace fm_index_gpu {
void IndexData::checkpoints() {
    c = output("c", 257);
    auto counts = e.buf("counts", 257);
    e.dispatch("clear", {counts}, e.blocks(257), 257);
    e.dispatch("symbols", {bwt, counts}, e.blocks(n), n);
    e.scan(counts, c, 257);
    columns = output("columns", 257);
    U present = 0;
    if (v2()) {
        auto flags = e.buf("presence", 257), ctrl = e.buf("v2ctrl", 3, true);
        e.dispatch("v2_columns", {counts, flags}, e.blocks(257), 257);
        e.scan(flags, columns, 257);
        e.dispatch("v2_compact", {flags, columns, ctrl}, e.blocks(257), 257);
        e.sync({ctrl}, false);
        present = *ptr(ctrl);
        if (!present || present > 257)
            throw runtime_error("Invalid alphabet size");
    } else {
        e.sync({c}, false);
        for (U i = 0; i < 257; i++) {
            U end = i == 256 ? n : ptr(c)[i + 1];
            ptr(columns)[i] = end > ptr(c)[i] ? present++ : UINT32_MAX;
        }
        e.sync({columns}, true);
    }
    U len = e.check(uint64_t(rows) * present);
    table = output("table", len);
    // Column-major scan includes counts of previous symbols, i.e. C[s].
    e.dispatch("checkpoints", {bwt, columns, table}, rows, n, b, 0, present, rows);
    e.scan(table, table, len);
}
GpuFMIndex::GpuFMIndex(string_view text, size_t spacing, GpuContext ctx)
    : d(make_shared<IndexData>(ctx)) {
    if (!spacing)
        throw invalid_argument("Zero checkpoint spacing");
    auto &e = d->e;
    if (text.size() >= UINT32_MAX)
        throw length_error("Text too long");
    U n = d->n = U(text.size() + 1);
    if (d->v3()) {
        d->spacing = spacing;
        if (n > UINT32_MAX / 2)
            throw length_error("V3 text exceeds safe uint32 range");
        try {
            bool compressed = false;
            e.stage("period", [&] { compressed = d->implicit(text); });
            if (compressed)
                return;
        } catch (...) {
            e.cancel();
            throw;
        }
    }
    e.check(n);
    U bins = e.check(256ull * e.blocks(n));
    // Five resident scratch arrays, SA, packed bytes, staging and recursive totals.
    uint64_t factor = e.opt.host ? 1 : 2;
    uint64_t wordsNeeded =
        5ull * n + bins + factor * (n + uint64_t(divup(n - 1, 4))) + 2ull * e.blocks(bins);
    if (d->v2()) {
        wordsNeeded += n / (d->v3() ? 4 : 8);
        wordsNeeded -= (factor - 1) * n;
    }
    if (wordsNeeded * 4 > e.budget)
        throw length_error("Suffix construction exceeds memory budget");
    d->spacing = spacing;
    d->b = U(min<size_t>(spacing, n + 1));
    d->rows = n / d->b + 1;
    try {
        auto words = e.buf("words", divup(n - 1, 4), true);
        pack(ptr(words), text);
        e.sync({words}, true);
        e.stage("suffix", [&] {
            if (d->v2())
                d->suffixV2(words);
            else
                d->suffix(words);
        });
        e.stage("bwt", [&] { d->transform(words); });
        e.stage("rank", [&] { d->checkpoints(); });
        if (!d->v2())
            e.sync({d->sa, d->bwt, d->table}, false);
    } catch (...) {
        e.cancel();
        throw;
    }
}
size_t GpuFMIndex::size() const { return d->n - 1; }
size_t GpuFMIndex::checkpoint_spacing() const { return d->spacing; }
size_t GpuFMIndex::rank(U s, size_t end) const {
    if (s > 256 || end > d->n)
        throw out_of_range("rank");
    if (d->v2())
        return d->rankV2(s, U(end), U(end)).first;
    U col = ptr(d->columns)[s];
    if (col == UINT32_MAX)
        return 0;
    U row = U(end) / d->b, v = ptr(d->table)[col * d->rows + row] - ptr(d->c)[s];
    auto data = ptr(d->bwt);
    for (U i = row * d->b; i < end; i++)
        v += data[i] == s;
    return v;
}
pair<size_t, size_t> GpuFMIndex::rank_pair(U s, size_t a, size_t b) const {
    if (a > b || b > d->n || s > 256)
        throw out_of_range("rank pair");
    if (d->v2())
        return d->rankV2(s, U(a), U(b));
    return {rank(s, a), rank(s, b)};
}
vector<U> IndexData::read(Buffer data, U len) {
    if (v2()) {
        auto out = e.buf("debugRead", len, true);
        e.dispatch("v2_copy", {data, out}, e.blocks(len), len);
        e.sync({out}, false);
        data = out;
    }
    return {ptr(data), ptr(data) + len};
}
vector<U> GpuFMIndex::suffix_array() const {
    if (d->period)
        return export_rows(0, d->n).first;
    return d->read(d->sa, d->n);
}
vector<U> GpuFMIndex::bwt() const {
    if (d->period)
        return export_rows(0, d->n).second;
    return d->read(d->bwt, d->n);
}
vector<U> GpuFMIndex::c_table() const { return d->read(d->c, 257); }
} // namespace fm_index_gpu
