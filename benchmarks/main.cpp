#include "benchmark_runner.hpp"

#include <cstddef>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

std::size_t parse_size(const char* option, const char* value) {
    try {
        std::size_t consumed = 0;
        const std::string text(value);
        if (text.empty() || text.front() == '-') {
            throw std::invalid_argument("value must be non-negative");
        }
        const unsigned long long parsed = std::stoull(text, &consumed);
        if (consumed != text.size() ||
            parsed > static_cast<unsigned long long>(std::numeric_limits<std::size_t>::max())) {
            throw std::invalid_argument("trailing characters");
        }
        return static_cast<std::size_t>(parsed);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("Invalid value for ") + option + ": " + value);
    }
}

int parse_int(const char* option, const char* value) {
    const std::size_t parsed = parse_size(option, value);
    if (parsed > static_cast<std::size_t>(2147483647)) {
        throw std::invalid_argument(std::string("Value is too large for ") + option);
    }
    return static_cast<int>(parsed);
}

void print_help(const char* program) {
    std::cout
        << "Usage: " << program << " [options]\n"
        << "  --min N          Smallest text in bytes (default 1024)\n"
        << "  --max N          Largest text in bytes (default 262144)\n"
        << "  --pattern N      Pattern length in bytes (default 32)\n"
        << "  --checkpoint N   Rank checkpoint spacing (default 256)\n"
        << "  --queries N      count() calls per timed run (default 1000)\n"
        << "  --warmups N      Untimed warmup runs (default 1)\n"
        << "  --repeats N      Timed runs used for median (default 7)\n"
        << "  --help            Show this message\n";
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        benchmark::Config config;
        for (int i = 1; i < argc; ++i) {
            const std::string option(argv[i]);
            if (option == "--help") {
                print_help(argv[0]);
                return 0;
            }
            if (i + 1 >= argc) {
                throw std::invalid_argument("Missing value for " + option);
            }
            const char* value = argv[++i];
            if (option == "--min") {
                config.min_text_size = parse_size(argv[i - 1], value);
            } else if (option == "--max") {
                config.max_text_size = parse_size(argv[i - 1], value);
            } else if (option == "--pattern") {
                config.pattern_size = parse_size(argv[i - 1], value);
            } else if (option == "--checkpoint") {
                config.checkpoint_spacing = parse_size(argv[i - 1], value);
            } else if (option == "--queries") {
                config.queries_per_run = parse_size(argv[i - 1], value);
            } else if (option == "--warmups") {
                config.warmups = parse_int(argv[i - 1], value);
            } else if (option == "--repeats") {
                config.repeats = parse_int(argv[i - 1], value);
            } else {
                throw std::invalid_argument("Unknown option: " + option);
            }
        }

        return benchmark::run(config);
    } catch (const std::exception& error) {
        std::cerr << "Benchmark error: " << error.what() << '\n';
        return 1;
    }
}
