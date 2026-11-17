#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace benchmark {

struct Config {
    std::size_t min_text_size = 1U << 20;
    std::size_t max_text_size = 1U << 24;
    std::vector<std::size_t> pattern_sizes{4, 16, 32, 128};
    std::size_t checkpoint_spacing = 256;
    // Zero selects an automatically calibrated batch. A positive value is a
    // caller-requested lower bound, useful for reproducible fixed workloads.
    std::size_t queries_per_run = 0;
    double minimum_batch_seconds = 0.01;
    std::string data_kind = "all";
    bool detailed = false;
    std::string text_file;
    std::string report_tsv;
    std::string runs_report_tsv;
    std::string memory_report_tsv;
    bool timing_only = false;
    int warmups = 2;
    int repeats = 10;
};

struct Sample {
    double median_seconds = 0.0;
    double minimum_seconds = 0.0;
    std::vector<double> runs_seconds;
};

struct MemorySnapshot {
    std::size_t live_bytes = 0;
    std::size_t peak_bytes = 0;
};

// Heap tracking is process-wide. reset_memory_peak() does not change the live
// byte count; it starts a new peak interval at the current live allocation.
MemorySnapshot memory_snapshot() noexcept;
void reset_memory_peak() noexcept;

// Makes a benchmark result externally observable so an optimizing compiler
// cannot remove the measured call merely because its result is otherwise dead.
void consume(std::uint64_t value) noexcept;

template <class Run, class Observe>
Sample measure(const Config& config, Run run, Observe observe) {
    // The measurement protocol intentionally follows the LAB1 benchmark:
    // untimed warmups, fenced timed repetitions, an observable result, and a
    // median calculated from the retained individual runs.
    using Clock = std::chrono::steady_clock;
    static_assert(Clock::is_steady, "Benchmark clock must be monotonic");

    if (config.repeats <= 0 || config.warmups < 0) {
        throw std::invalid_argument("Invalid benchmark repeat/warmup count");
    }

    for (int i = 0; i < config.warmups; ++i) {
        run();
        consume(static_cast<std::uint64_t>(observe()));
    }

    std::vector<double> seconds;
    seconds.reserve(static_cast<std::size_t>(config.repeats));
    for (int i = 0; i < config.repeats; ++i) {
        std::atomic_signal_fence(std::memory_order_seq_cst);
        const auto start = Clock::now();
        run();
        const auto end = Clock::now();
        std::atomic_signal_fence(std::memory_order_seq_cst);

        // Observation and any cleanup it performs are deliberately untimed.
        consume(static_cast<std::uint64_t>(observe()));
        seconds.push_back(std::chrono::duration<double>(end - start).count());
    }

    auto sorted = seconds;
    std::sort(sorted.begin(), sorted.end());
    const std::size_t middle = sorted.size() / 2;
    const double median = sorted.size() % 2 != 0
        ? sorted[middle]
        : (sorted[middle - 1] + sorted[middle]) / 2.0;
    return {median, sorted.front(), std::move(seconds)};
}

} // namespace benchmark
