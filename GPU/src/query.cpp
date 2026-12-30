#include "internal.hpp"
namespace fm_index_gpu {
static pair<U, U> interval(const GpuFMIndex &index, IndexData &d, string_view pattern) {
    if (pattern.empty())
        throw invalid_argument("Empty pattern");
    d.path = "host";
    U lo = 0, hi = d.n;
    for (auto i = pattern.rbegin(); i != pattern.rend() && lo < hi; ++i) {
        U s = 1 + static_cast<unsigned char>(*i);
        auto [a, b] = index.rank_pair(s, lo, hi);
        lo = ptr(d.c)[s] + a;
        hi = ptr(d.c)[s] + b;
    }
    return {lo, hi};
}
size_t GpuFMIndex::count(string_view p) const {
    if (d->v2())
        return count_many({p}).front();
    auto [a, b] = interval(*this, *d, p);
    return b - a;
}
Positions GpuFMIndex::locate(string_view p) const {
    if (d->v2()) {
        auto result = locate_many({p});
        return move(result.front());
    }
    auto [a, b] = interval(*this, *d, p);
    Positions hits(ptr(d->sa) + a, ptr(d->sa) + b);
    sort(hits.begin(), hits.end());
    return hits;
}
string GpuFMIndex::path() const { return d->path; }
vector<pair<U, U>> IndexData::search(const Patterns &patterns) {
    for (auto p : patterns)
        if (p.empty())
            throw invalid_argument("Empty pattern");
    path = patterns.empty() ? "empty" : "gpu";
    vector<pair<U, U>> result;
    result.reserve(patterns.size());
    for (size_t first = 0; first < patterns.size();) {
        U count = 0, bytes = 0;
        while (count < 65536 && first + count < patterns.size()) {
            auto len = patterns[first + count].size();
            if (len > e.limit || len > UINT32_MAX)
                throw length_error("Pattern too long");
            if (count && uint64_t(bytes) + len > min<U>(1 << 24, e.limit))
                break;
            bytes += U(len);
            ++count;
        }
        auto words = e.buf("patterns", divup(bytes, 4), true),
             meta = e.buf("meta", 2 * count, true), out = e.buf("intervals", 2 * count, true);
        U offset = 0;
        for (U i = 0; i < count; i++) {
            auto p = patterns[first + i];
            pack(ptr(words), p, offset);
            ptr(meta)[2 * i] = offset;
            ptr(meta)[2 * i + 1] = U(p.size());
            offset += U(p.size());
        }
        e.sync({words, meta}, true);
        e.dispatch("count_many", {words, meta, c, columns, table, bwt, out}, e.blocks(count), count,
                   b, 0, n, rows);
        e.sync({out}, false);
        for (U i = 0; i < count; i++) {
            U a = ptr(out)[2 * i], z = ptr(out)[2 * i + 1];
            if (a > z || z > n)
                throw runtime_error("Invalid search interval");
            result.emplace_back(a, z);
        }
        first += count;
    }
    return result;
}
Positions GpuFMIndex::count_many(const Patterns &p) const {
    if (d->v2())
        return d->queryV2(p, nullptr);
    Positions result;
    for (auto [a, b] : d->search(p))
        result.push_back(b - a);
    return result;
}
vector<Positions> GpuFMIndex::locate_many(const Patterns &patterns) const {
    if (d->v2()) {
        vector<Positions> hits;
        d->queryV2(patterns, &hits);
        return hits;
    }
    auto ranges = d->search(patterns);
    auto &e = d->e;
    size_t total = 0;
    for (auto [a, b] : ranges) {
        if (b - a > e.opt.max_hits - total)
            throw length_error("Batch exceeds hit budget");
        total += b - a;
    }
    vector<Positions> result(ranges.size());
    if (ranges.empty())
        return result;
    if (!total || total < e.opt.gather_threshold) {
        d->path = "gpu+host extraction";
        for (size_t i = 0; i < ranges.size(); i++) {
            auto [a, b] = ranges[i];
            result[i].assign(ptr(d->sa) + a, ptr(d->sa) + b);
        }
    } else {
        d->path = "gpu gather+host sort";
        // Split even a single large interval. Each segment holds output start and SA start.
        U cap = U(min<size_t>(total, 1 << 20));
        auto meta = e.buf("meta", 2 * min<size_t>(65536, ranges.size()), true),
             hits = e.buf("hits", cap, true);
        size_t next = 0;
        while (next < ranges.size()) {
            U used = 0;
            vector<size_t> owners;
            while (next < ranges.size() && used < cap && owners.size() < 65536) {
                auto &[a, b] = ranges[next];
                if (a < b) {
                    ptr(meta)[2 * owners.size()] = used;
                    ptr(meta)[2 * owners.size() + 1] = a;
                    owners.push_back(next);
                    U len = min(cap - used, b - a);
                    used += len;
                    a += len;
                }
                if (a == b)
                    ++next;
            }
            if (!used)
                continue;
            e.sync({meta}, true);
            e.dispatch("gather", {d->sa, meta, hits}, e.blocks(used), used, U(owners.size()));
            e.sync({hits}, false);
            for (U i = 0; i < owners.size(); ++i) {
                auto &v = result[owners[i]];
                v.insert(v.end(), ptr(hits) + ptr(meta)[2 * i],
                         ptr(hits) + (i + 1 == owners.size() ? used : ptr(meta)[2 * i + 2]));
            }
        }
    }
    for (auto &v : result)
        sort(v.begin(), v.end());
    return result;
}
} // namespace fm_index_gpu
