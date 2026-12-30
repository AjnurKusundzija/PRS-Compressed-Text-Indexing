#include "internal.hpp"
#include <numeric>
#include <random>
using namespace fm_index_gpu;
int main() try {
    for (bool host : {true, false})
        for (U width : {128, 256}) {
            Engine e({host, width, -1, 17});
            mt19937 random(123);
            for (U n : {0, 1, 127, 128, 129, 255, 256, 257, 1093, 66001}) {
                auto a = e.buf("a", n, true), b = e.buf("b", n, true), r = e.buf("r", n, true);
                vector<U> ref(n);
                for (U i = 0; i < n; i++)
                    ptr(a)[i] = random() % 57;
                exclusive_scan(ptr(a), ptr(a) + n, ref.begin(), 0u);
                e.sync({a}, true);
                e.scan(a, b, n);
                e.sync({b}, false);
                if (!equal(ref.begin(), ref.end(), ptr(b)))
                    throw runtime_error("scan mismatch");
                iota(ref.begin(), ref.end(), 0);
                copy(ref.begin(), ref.end(), ptr(a));
                for (U i = 0; i < n; i++)
                    ptr(r)[i] = i % 7 ? 256 : random() % 257;
                e.sync({a, r}, true);
                for (U shift : {0, 8}) {
                    e.radix(a, r, b, n, 0, shift);
                    swap(a, b);
                    stable_sort(ref.begin(), ref.end(), [&](U x, U y) {
                        return ((ptr(r)[x] >> shift) & 255) < ((ptr(r)[y] >> shift) & 255);
                    });
                }
                e.sync({a}, false);
                if (!equal(ref.begin(), ref.end(), ptr(a)))
                    throw runtime_error("radix mismatch");
            }
        }
    return 0;
} catch (const Unavailable &ex) {
    cerr << ex.what();
    return 77;
}
