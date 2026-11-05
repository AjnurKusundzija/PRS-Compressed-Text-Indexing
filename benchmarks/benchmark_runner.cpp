#include "benchmark_runner.hpp"

#include "fm_index/fm_index.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace benchmark {
namespace {

struct Row {
    std::size_t text_size = 0;
    double build_median_ms = 0.0;
    double build_minimum_ms = 0.0;
    double count_ns_per_query = 0.0;
    double count_minimum_ns_per_query = 0.0;
    double locate_median_us = 0.0;
    double locate_minimum_us = 0.0;
    std::size_t build_peak_bytes = 0;
    std::size_t index_bytes = 0;
    std::size_t count_peak_bytes = 0;
    std::size_t locate_peak_bytes = 0;
    std::size_t matches = 0;
};

std::string make_text(std::size_t size) {
    std::string text(size, '\0');
    std::uint64_t state = 0x9e3779b97f4a7c15ULL ^ size;
    for (char& byte : text) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        byte = static_cast<char>('A' + ((state >> 32U) & 7U));
    }
    return text;
}

std::string make_pattern(const std::string& text, std::size_t requested_size) {
    const std::size_t size = std::min(text.size(), requested_size);
    const std::size_t start = (text.size() - size) / 2;
    return text.substr(start, size);
}

std::size_t positive_difference(std::size_t high, std::size_t low) noexcept {
    return high >= low ? high - low : 0;
}

Row measure_size(const Config& config, std::size_t text_size) {
    const std::string text = make_text(text_size);
    const std::string pattern = make_pattern(text, config.pattern_size);

    std::unique_ptr<fm_index::FMIndex> timed_index;
    std::uint64_t build_observation = 0;
    const Sample build_sample = measure(
        config,
        [&] {
            timed_index = std::make_unique<fm_index::FMIndex>(
                std::string_view(text), config.checkpoint_spacing);
        },
        [&] {
            build_observation ^= static_cast<std::uint64_t>(timed_index->size());
            timed_index.reset(); // Destruction is intentionally outside the timed interval.
            return build_observation;
        });

    const MemorySnapshot before_build = memory_snapshot();
    reset_memory_peak();
    auto index = std::make_unique<fm_index::FMIndex>(
        std::string_view(text), config.checkpoint_spacing);
    const MemorySnapshot after_build = memory_snapshot();
    const std::size_t index_bytes = positive_difference(after_build.live_bytes, before_build.live_bytes);
    const std::size_t build_peak_bytes = positive_difference(after_build.peak_bytes, before_build.live_bytes);

    std::uint64_t count_observation = 0;
    const Sample count_sample = measure(
        config,
        [&] {
            std::size_t total = 0;
            for (std::size_t query = 0; query < config.queries_per_run; ++query) {
                total += index->count(pattern);
            }
            count_observation ^= static_cast<std::uint64_t>(total);
        },
        [&] { return count_observation; });

    const MemorySnapshot before_count = memory_snapshot();
    reset_memory_peak();
    const std::size_t matches = index->count(pattern);
    consume(static_cast<std::uint64_t>(matches));
    const MemorySnapshot after_count = memory_snapshot();
    const std::size_t count_peak_bytes = positive_difference(after_count.peak_bytes, before_count.live_bytes);

    std::vector<std::size_t> positions;
    std::uint64_t locate_observation = 0;
    const Sample locate_sample = measure(
        config,
        [&] { positions = index->locate(pattern); },
        [&] {
            locate_observation ^= static_cast<std::uint64_t>(positions.size());
            std::vector<std::size_t>{}.swap(positions); // Untimed result cleanup.
            return locate_observation;
        });

    const MemorySnapshot before_locate = memory_snapshot();
    reset_memory_peak();
    positions = index->locate(pattern);
    consume(static_cast<std::uint64_t>(positions.size()));
    const MemorySnapshot after_locate = memory_snapshot();
    const std::size_t locate_peak_bytes = positive_difference(after_locate.peak_bytes, before_locate.live_bytes);

    return {
        text_size,
        build_sample.median_seconds * 1e3,
        build_sample.minimum_seconds * 1e3,
        count_sample.median_seconds * 1e9 / static_cast<double>(config.queries_per_run),
        count_sample.minimum_seconds * 1e9 / static_cast<double>(config.queries_per_run),
        locate_sample.median_seconds * 1e6,
        locate_sample.minimum_seconds * 1e6,
        build_peak_bytes,
        index_bytes,
        count_peak_bytes,
        locate_peak_bytes,
        matches
    };
}

void print_config(const Config& config) {
    std::cout << "Sequential FM-index benchmark (Release build recommended)\n"
              << "Clock: std::chrono::steady_clock; warmups=" << config.warmups
              << ", repeats=" << config.repeats
              << ", count queries/run=" << config.queries_per_run
              << ", pattern bytes=" << config.pattern_size
              << ", checkpoint spacing=" << config.checkpoint_spacing << "\n\n";
}

void print_time_header() {
    std::cout << "Time complexity (median and minimum across timed runs)\n"
              << std::right
              << std::setw(10) << "n [B]"
              << std::setw(16) << "build med [ms]"
              << std::setw(16) << "build min [ms]"
              << std::setw(18) << "count med [ns/q]"
              << std::setw(18) << "count min [ns/q]"
              << std::setw(18) << "locate med [us]"
              << std::setw(18) << "locate min [us]"
              << std::setw(10) << "matches" << '\n';
}

void print_time_row(const Row& row) {
    std::cout << std::fixed << std::setprecision(3) << std::right
              << std::setw(10) << row.text_size
              << std::setw(16) << row.build_median_ms
              << std::setw(16) << row.build_minimum_ms
              << std::setw(18) << row.count_ns_per_query
              << std::setw(18) << row.count_minimum_ns_per_query
              << std::setw(18) << row.locate_median_us
              << std::setw(18) << row.locate_minimum_us
              << std::setw(10) << row.matches << '\n';
}

void print_memory_header() {
    std::cout << "\nMemory complexity (operation-attributable C++ heap bytes)\n"
              << std::right
              << std::setw(10) << "n [B]"
              << std::setw(18) << "build peak [KiB]"
              << std::setw(18) << "index [KiB]"
              << std::setw(16) << "count extra [B]"
              << std::setw(18) << "locate extra [B]" << '\n';
}

void print_memory_row(const Row& row) {
    constexpr double bytes_per_kibibyte = 1024.0;
    std::cout << std::fixed << std::setprecision(3) << std::right
              << std::setw(10) << row.text_size
              << std::setw(18) << static_cast<double>(row.build_peak_bytes) / bytes_per_kibibyte
              << std::setw(18) << static_cast<double>(row.index_bytes) / bytes_per_kibibyte
              << std::setw(16) << row.count_peak_bytes
              << std::setw(18) << row.locate_peak_bytes << '\n';
}

} // namespace

void validate(const Config& config) {
    if (config.min_text_size == 0 || config.max_text_size < config.min_text_size) {
        throw std::invalid_argument("Text sizes must satisfy 0 < min <= max");
    }
    if (config.pattern_size == 0 || config.checkpoint_spacing == 0 ||
        config.queries_per_run == 0) {
        throw std::invalid_argument("Pattern, checkpoint spacing and query count must be positive");
    }
    if (config.repeats <= 0 || config.warmups < 0) {
        throw std::invalid_argument("Repeats must be positive and warmups non-negative");
    }
}

int run(const Config& config) {
    validate(config);

    // Initialize one-time library/runtime state before taking memory baselines.
    {
        const fm_index::FMIndex warmup_index("BANANA", config.checkpoint_spacing);
        consume(static_cast<std::uint64_t>(warmup_index.count("ANA")));
    }

    print_config(config);
    std::vector<Row> rows;
    for (std::size_t size = config.min_text_size;;) {
        rows.push_back(measure_size(config, size));
        if (size >= config.max_text_size) {
            break;
        }
        if (size > std::numeric_limits<std::size_t>::max() / 2) {
            size = config.max_text_size;
        } else {
            size = std::min(config.max_text_size, size * 2);
        }
    }

    print_time_header();
    for (const Row& row : rows) {
        print_time_row(row);
    }
    print_memory_header();
    for (const Row& row : rows) {
        print_memory_row(row);
    }

    std::cout << "\nMemory columns report C++ heap allocations attributable to the measured operation.\n"
              << "They exclude stack/static storage and operating-system allocator overhead.\n";
    return 0;
}

} // namespace benchmark
