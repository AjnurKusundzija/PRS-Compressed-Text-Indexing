#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace gpu_benchmark {
inline std::string dataset(std::string kind, std::size_t n) {
    using namespace std;
    string text(n, ' ');
    if (kind == "random") {
        uint64_t state = 0x9e3779b97f4a7c15ULL ^ n;
        for (char &c : text) {
            state = state * 6364136223846793005ULL + 1442695040888963407ULL;
            c = char('A' + ((state >> 32) & 7));
        }
    } else {
        string_view seed =
            kind == "natural"
                ? "The FM index combines the Burrows Wheeler transform with rank queries. "
                  "It supports compact full text search while preserving exact byte matches. "
                  "Benchmark inputs should represent ordinary prose as well as synthetic data. "
                : "ABRACADABRA_ABRACADABRA_";
        for (size_t i = 0; i < n; i++)
            text[i] = seed[i % seed.size()];
    }
    return text;
}
} // namespace gpu_benchmark
