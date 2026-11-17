#include "benchmark_runner.hpp"

#include <cmath>
#include <cstddef>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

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

std::vector<std::size_t> parse_sizes(const char* option, const char* value) {
    std::vector<std::size_t> sizes;
    const std::string list(value);
    std::size_t begin = 0;
    while (begin <= list.size()) {
        const std::size_t comma = list.find(',', begin);
        const std::string item = list.substr(begin, comma - begin);
        sizes.push_back(parse_size(option, item.c_str()));
        if (comma == std::string::npos) {
            break;
        }
        begin = comma + 1;
    }
    return sizes;
}

double parse_positive_double(const char* option, const char* value) {
    try {
        std::size_t consumed = 0;
        const std::string text(value);
        const double parsed = std::stod(text, &consumed);
        if (consumed != text.size() || !(parsed > 0.0) || !std::isfinite(parsed)) {
            throw std::invalid_argument("value must be positive");
        }
        return parsed;
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("Invalid value for ") + option + ": " + value);
    }
}

void print_help(const char* program) {
    std::cout
        << "Usage: " << program << " [options]\n"
        << "  --min N          Smallest text in bytes (default 1048576)\n"
        << "  --max N          Largest text in bytes (default 16777216)\n"
        << "  --patterns LIST  Comma-separated pattern lengths (default 4,16,32,128)\n"
        << "  --pattern N      One pattern length (backward-compatible alias)\n"
        << "  --data KIND      random, natural, repetitive or all (default all)\n"
        << "  --checkpoint N   Rank checkpoint spacing (default 256)\n"
        << "  --queries N      Lower bound per timed batch (default 0 = automatic)\n"
        << "  --min-batch-ms N Minimum timed query-batch duration (default 10)\n"
        << "  --warmups N      Untimed warmup runs (default 2)\n"
        << "  --repeats N      Timed runs used for median (default 10)\n"
        << "  --detailed       Measure components and print diagnostic tables\n"
        << "  --text-file PATH Benchmark file prefixes instead of generated datasets\n"
        << "                    File must contain at least --max bytes; never repeated.\n"
        << "  --report-tsv PATH Save detailed timing measurements\n"
        << "  --runs-report-tsv PATH Save every individual timing run\n"
        << "  --memory-report-tsv PATH Save detailed heap measurements\n"
        << "  --timing-only    Skip the separate heap-measurement pass\n"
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
            if (option == "--detailed") {
                config.detailed = true;
                continue;
            }
            if (option == "--timing-only") {
                config.timing_only = true;
                continue;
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
                config.pattern_sizes = {parse_size(argv[i - 1], value)};
            } else if (option == "--patterns") {
                config.pattern_sizes = parse_sizes(argv[i - 1], value);
            } else if (option == "--data") {
                config.data_kind = value;
            } else if (option == "--text-file") {
                config.text_file = value;
            } else if (option == "--report-tsv") {
                config.report_tsv = value;
                config.detailed = true;
            } else if (option == "--runs-report-tsv") {
                config.runs_report_tsv = value;
                config.detailed = true;
            } else if (option == "--memory-report-tsv") {
                config.memory_report_tsv = value;
                config.detailed = true;
            } else if (option == "--checkpoint") {
                config.checkpoint_spacing = parse_size(argv[i - 1], value);
            } else if (option == "--queries") {
                config.queries_per_run = parse_size(argv[i - 1], value);
            } else if (option == "--min-batch-ms") {
                config.minimum_batch_seconds = parse_positive_double(argv[i - 1], value) / 1e3;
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
