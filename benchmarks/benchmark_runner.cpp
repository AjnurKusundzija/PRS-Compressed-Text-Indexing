#include "benchmark_runner.hpp"

#include "fm_index/backward_search.hpp"
#include "fm_index/bwt.hpp"
#include "fm_index/c_table.hpp"
#include "fm_index/checkpoint_rank.hpp"
#include "fm_index/fm_index.hpp"
#include "fm_index/locate.hpp"
#include "fm_index/suffix_array.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace benchmark {
namespace {

struct Dataset { std::string name; std::string text; };
struct Query {
    std::string pattern;
    std::size_t matches = 0;
    fm_index::SearchInterval interval{};
};
struct QuerySet {
    std::size_t pattern_size = 0;
    std::vector<Query> queries;
};

struct PreparedIndex {
    std::vector<std::size_t> suffix_array;
    std::vector<fm_index::BwtSymbol> bwt;
    fm_index::CTable c_table{};
    fm_index::CheckpointRank rank;

    PreparedIndex(std::string_view text, std::size_t checkpoint_spacing)
        : suffix_array(fm_index::build_suffix_array(text)),
          bwt(fm_index::build_bwt(text, suffix_array)),
          c_table(fm_index::build_c_table(bwt)),
          rank(bwt, checkpoint_spacing) {}
};

std::string make_random_text(std::size_t size) {
    std::string text(size, '\0');
    std::uint64_t state = 0x9e3779b97f4a7c15ULL ^ size;
    for (char& byte : text) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        byte = static_cast<char>('A' + ((state >> 32U) & 7U));
    }
    return text;
}

std::string repeat_to_size(std::string_view seed, std::size_t size) {
    std::string text;
    text.reserve(size);
    while (text.size() < size) {
        const std::size_t remaining = size - text.size();
        text.append(seed.data(), std::min(seed.size(), remaining));
    }
    return text;
}

std::vector<Dataset> make_datasets(const Config& config, std::size_t size) {
    static constexpr std::string_view natural_seed =
        "The FM index combines the Burrows Wheeler transform with rank queries. "
        "It supports compact full text search while preserving exact byte matches. "
        "Benchmark inputs should represent ordinary prose as well as synthetic data. ";
    static constexpr std::string_view repetitive_seed = "ABRACADABRA_ABRACADABRA_";
    const auto include = [&](std::string_view kind) {
        return config.data_kind == "all" || config.data_kind == kind;
    };

    std::vector<Dataset> datasets;
    if (include("random")) datasets.push_back({"random", make_random_text(size)});
    if (include("natural")) datasets.push_back({"natural", repeat_to_size(natural_seed, size)});
    if (include("repetitive")) datasets.push_back({"repetitive", repeat_to_size(repetitive_seed, size)});
    return datasets;
}

std::size_t count_occurrences(std::string_view text, std::string_view pattern) {
    std::size_t count = 0;
    for (std::size_t position = text.find(pattern); position != std::string_view::npos;
         position = text.find(pattern, position + 1)) {
        ++count;
    }
    return count;
}

QuerySet make_query_set(std::string_view text, std::size_t pattern_size) {
    QuerySet result{pattern_size, {}};
    if (pattern_size > text.size()) return result;

    std::set<std::string> seen;
    std::vector<Query> candidates;
    const std::size_t available = text.size() - pattern_size + 1;
    constexpr std::size_t candidate_count = 24;
    for (std::size_t i = 0; i < candidate_count; ++i) {
        const std::size_t start = available == 1
            ? 0 : (i * (available - 1)) / (candidate_count - 1);
        std::string pattern(text.substr(start, pattern_size));
        if (seen.insert(pattern).second) {
            candidates.push_back({pattern, count_occurrences(text, pattern), {}});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Query& left, const Query& right) {
        return left.matches != right.matches ? left.matches < right.matches
                                             : left.pattern < right.pattern;
    });
    if (!candidates.empty()) {
        const std::vector<std::size_t> picks{0, candidates.size() / 4,
            candidates.size() / 2, (candidates.size() * 3) / 4, candidates.size() - 1};
        for (std::size_t pick : picks) {
            const Query& candidate = candidates[pick];
            if (std::none_of(result.queries.begin(), result.queries.end(), [&](const Query& query) {
                    return query.pattern == candidate.pattern;
                })) {
                result.queries.push_back(candidate);
            }
        }
    }

    // All generated texts are ASCII, so these patterns are guaranteed absent.
    for (unsigned int variant = 0; variant < 2; ++variant) {
        std::string missing(pattern_size, static_cast<char>(0xff));
        if (pattern_size > 1) missing[1] = static_cast<char>(variant);
        else missing[0] = static_cast<char>(0xfeU - variant);
        result.queries.push_back({std::move(missing), 0, {}});
    }
    return result;
}

std::vector<QuerySet> make_query_sets(
    const Config& config, std::string_view text, const PreparedIndex& prepared) {
    std::vector<QuerySet> sets;
    for (std::size_t pattern_size : config.pattern_sizes) {
        QuerySet set = make_query_set(text, pattern_size);
        if (set.queries.empty()) continue;
        for (Query& query : set.queries) {
            query.interval = fm_index::backward_search(query.pattern, prepared.c_table, prepared.rank);
            if (query.interval.size() != query.matches) {
                throw std::logic_error("Prepared benchmark query has an inconsistent match count");
            }
        }
        sets.push_back(std::move(set));
    }
    return sets;
}

std::string hit_profile(const QuerySet& set) {
    std::size_t zero = 0, one = 0, few = 0, many = 0;
    for (const Query& query : set.queries) {
        if (query.matches == 0) ++zero;
        else if (query.matches == 1) ++one;
        else if (query.matches <= 16) ++few;
        else ++many;
    }
    return std::to_string(zero) + "/" + std::to_string(one) + "/" +
        std::to_string(few) + "/" + std::to_string(many);
}

std::size_t total_matches(const QuerySet& set) {
    std::size_t total = 0;
    for (const Query& query : set.queries) total += query.matches;
    return total;
}

#ifndef BENCHMARK_MEMORY_MODE

struct TimedBatch { Sample sample; std::size_t queries_per_run = 0; };

template <class Operation>
TimedBatch measure_query_batch(const Config& config, std::size_t distinct, Operation operation) {
    using Clock = std::chrono::steady_clock;
    std::size_t count = distinct;
    const auto run_batch = [&](std::size_t batch_size) {
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < batch_size; ++i) {
            value ^= static_cast<std::uint64_t>(operation(i));
        }
        consume(value);
        return value;
    };

    const auto start = Clock::now();
    run_batch(count);
    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    if (elapsed > 0.0 && elapsed < config.minimum_batch_seconds) {
        constexpr std::size_t maximum_queries = 10'000'000;
        const double scaled = std::ceil(static_cast<double>(count) *
                                        config.minimum_batch_seconds / elapsed);
        count = static_cast<std::size_t>(
            std::min(scaled, static_cast<double>(maximum_queries)));
    }
    count = std::max(count, config.queries_per_run);

    std::uint64_t observation = 0;
    Sample sample = measure(config,
        [&] { observation ^= run_batch(count); },
        [&] { return observation; });
    return {std::move(sample), count};
}

void print_build_time_row(const Dataset& dataset, std::string_view component, const Sample& sample) {
    std::cout << dataset.name << '\t' << dataset.text.size() << '\t' << component << '\t'
              << std::fixed << std::setprecision(3) << sample.median_seconds * 1e3 << '\t'
              << sample.minimum_seconds * 1e3 << '\n';
}

template <class Operation>
void print_query_time_row(const Config& config, const Dataset& dataset,
                          const QuerySet& queries, std::string_view name, Operation operation) {
    const TimedBatch timed = measure_query_batch(config, queries.queries.size(), operation);
    const double divisor = static_cast<double>(timed.queries_per_run);
    std::cout << dataset.name << '\t' << dataset.text.size() << '\t'
              << queries.pattern_size << '\t' << queries.queries.size() << '\t'
              << hit_profile(queries) << '\t' << total_matches(queries) << '\t' << name << '\t'
              << timed.queries_per_run << '\t' << std::fixed << std::setprecision(3)
              << timed.sample.median_seconds * 1e6 / divisor << '\t'
              << timed.sample.minimum_seconds * 1e6 / divisor << '\n';
}

void run_time_for_dataset(const Config& config, const Dataset& dataset) {
    const std::string_view text(dataset.text);
    PreparedIndex prepared(text, config.checkpoint_spacing);
    const std::vector<QuerySet> query_sets = make_query_sets(config, text, prepared);

    std::cout << "\nDataset: " << dataset.name << ", text_B=" << dataset.text.size() << "\n"
              << "Measured execution time: construction\n"
              << "data\ttext_B\tcomponent\tmedian_ms\tminimum_ms\n";

    std::unique_ptr<fm_index::FMIndex> full_index;
    Sample sample = measure(config,
        [&] { full_index = std::make_unique<fm_index::FMIndex>(text, config.checkpoint_spacing); },
        [&] { const auto value = full_index->size(); full_index.reset(); return value; });
    print_build_time_row(dataset, "FM-index", sample);

    std::vector<std::size_t> suffix_array;
    sample = measure(config,
        [&] { suffix_array = fm_index::build_suffix_array(text); },
        [&] { const auto value = suffix_array.size();
              std::vector<std::size_t>{}.swap(suffix_array); return value; });
    print_build_time_row(dataset, "suffix-array", sample);

    std::vector<fm_index::BwtSymbol> bwt;
    sample = measure(config,
        [&] { bwt = fm_index::build_bwt(text, prepared.suffix_array); },
        [&] { const auto value = bwt.size();
              std::vector<fm_index::BwtSymbol>{}.swap(bwt); return value; });
    print_build_time_row(dataset, "BWT", sample);

    fm_index::CTable c_table{};
    sample = measure(config,
        [&] { c_table = fm_index::build_c_table(prepared.bwt); },
        [&] { return c_table.back(); });
    print_build_time_row(dataset, "C-table", sample);

    std::vector<std::vector<fm_index::BwtSymbol>> rank_inputs(
        static_cast<std::size_t>(config.warmups + config.repeats), prepared.bwt);
    std::size_t input_index = 0;
    std::unique_ptr<fm_index::CheckpointRank> rank;
    sample = measure(config,
        [&] { rank = std::make_unique<fm_index::CheckpointRank>(
                  std::move(rank_inputs[input_index++]), config.checkpoint_spacing); },
        [&] { const auto value = rank->checkpoint_count(); rank.reset(); return value; });
    print_build_time_row(dataset, "checkpoint-rank", sample);

    std::cout << "\nMeasured execution time: queries\n"
              << "data\ttext_B\tpattern_B\tdistinct_queries\thits_0/1/few/many\t"
                 "matches_per_set\toperation\tqueries_per_run\tmedian_us/query\tminimum_us/query\n";

    const TimedBatch rank_queries = measure_query_batch(config,
        std::min<std::size_t>(prepared.bwt.size(), 257), [&](std::size_t i) {
            const auto symbol = prepared.bwt[i % prepared.bwt.size()];
            const std::size_t end = (i * 104729U) % (prepared.rank.size() + 1);
            return prepared.rank.rank(symbol, end);
        });
    std::cout << dataset.name << '\t' << dataset.text.size()
              << "\t-\t-\t-\t-\trank\t" << rank_queries.queries_per_run << '\t'
              << std::fixed << std::setprecision(3)
              << rank_queries.sample.median_seconds * 1e6 /
                     static_cast<double>(rank_queries.queries_per_run) << '\t'
              << rank_queries.sample.minimum_seconds * 1e6 /
                     static_cast<double>(rank_queries.queries_per_run) << '\n';

    const fm_index::FMIndex public_index(text, config.checkpoint_spacing);
    for (const QuerySet& queries : query_sets) {
        print_query_time_row(config, dataset, queries, "backward-search", [&](std::size_t i) {
            const Query& query = queries.queries[i % queries.queries.size()];
            return fm_index::backward_search(query.pattern, prepared.c_table, prepared.rank).size();
        });
        print_query_time_row(config, dataset, queries, "extract+sort", [&](std::size_t i) {
            const Query& query = queries.queries[i % queries.queries.size()];
            return fm_index::locate(prepared.suffix_array, query.interval).size();
        });
        print_query_time_row(config, dataset, queries, "count()", [&](std::size_t i) {
            const Query& query = queries.queries[i % queries.queries.size()];
            return public_index.count(query.pattern);
        });
        print_query_time_row(config, dataset, queries, "locate()", [&](std::size_t i) {
            const Query& query = queries.queries[i % queries.queries.size()];
            return public_index.locate(query.pattern).size();
        });
    }
}

void run_time(const Config& config) {
    std::cout << "Sequential FM-index benchmark: measured execution time\n"
              << "Allocator: standard (heap tracking disabled); clock: steady_clock; warmups="
              << config.warmups << ", repeats=" << config.repeats
              << ", minimum query batch=" << config.minimum_batch_seconds * 1e3 << " ms\n"
              << "Inputs and query sets are prepared before timed regions. Build-result destruction is untimed.\n"
              << "Batched extract+sort and locate() include destruction of each returned vector.\n"
              << "Hit profile means distinct queries with 0/1/2-16/>16 matches.\n";

    for (std::size_t size = config.min_text_size;;) {
        const auto datasets = make_datasets(config, size);
        for (const Dataset& dataset : datasets) run_time_for_dataset(config, dataset);
        if (size >= config.max_text_size) break;
        size = size > std::numeric_limits<std::size_t>::max() / 2
            ? config.max_text_size : std::min(config.max_text_size, size * 2);
    }
}

#else

std::size_t positive_difference(std::size_t high, std::size_t low) noexcept {
    return high >= low ? high - low : 0;
}

struct MemoryResult {
    std::size_t retained_heap = 0;
    std::size_t peak_extra_heap = 0;
    std::size_t temporary_heap = 0;
    std::size_t logical_result = 0;
};

template <class Build, class LogicalSize>
MemoryResult measure_memory(Build build, LogicalSize logical_size) {
    const MemorySnapshot before = memory_snapshot();
    reset_memory_peak();
    build();
    const MemorySnapshot after = memory_snapshot();
    const std::size_t retained = positive_difference(after.live_bytes, before.live_bytes);
    const std::size_t peak = positive_difference(after.peak_bytes, before.live_bytes);
    return {retained, peak, positive_difference(peak, retained), logical_size()};
}

void print_memory_row(const Dataset& dataset, std::string_view component,
                      std::string_view pattern_size, std::string_view distinct,
                      std::string_view profile, std::size_t matches,
                      const MemoryResult& result) {
    std::cout << dataset.name << '\t' << dataset.text.size() << '\t' << component << '\t'
              << pattern_size << '\t' << distinct << '\t' << profile << '\t' << matches << '\t'
              << result.logical_result << '\t' << result.retained_heap << '\t'
              << result.temporary_heap << '\t' << result.peak_extra_heap << '\n';
}

template <class Operation>
MemoryResult maximum_query_memory(const QuerySet& queries, Operation operation) {
    MemoryResult maximum{};
    for (const Query& query : queries.queries) {
        const MemoryResult current = operation(query);
        maximum.retained_heap = std::max(maximum.retained_heap, current.retained_heap);
        maximum.peak_extra_heap = std::max(maximum.peak_extra_heap, current.peak_extra_heap);
        maximum.temporary_heap = std::max(maximum.temporary_heap, current.temporary_heap);
        maximum.logical_result = std::max(maximum.logical_result, current.logical_result);
    }
    return maximum;
}

void run_memory_for_dataset(const Config& config, const Dataset& dataset) {
    const std::string_view text(dataset.text);
    PreparedIndex prepared(text, config.checkpoint_spacing);
    const std::vector<QuerySet> query_sets = make_query_sets(config, text, prepared);

    std::unique_ptr<fm_index::FMIndex> full_index;
    MemoryResult result = measure_memory(
        [&] { full_index = std::make_unique<fm_index::FMIndex>(text, config.checkpoint_spacing); },
        [] { return std::size_t{0}; });
    result.logical_result = result.retained_heap;
    print_memory_row(dataset, "FM-index", "-", "-", "-", 0, result);
    full_index.reset();

    std::vector<std::size_t> suffix_array;
    result = measure_memory([&] { suffix_array = fm_index::build_suffix_array(text); },
                            [&] { return suffix_array.size() * sizeof(std::size_t); });
    print_memory_row(dataset, "suffix-array", "-", "-", "-", 0, result);
    std::vector<std::size_t>{}.swap(suffix_array);

    std::vector<fm_index::BwtSymbol> bwt;
    result = measure_memory([&] { bwt = fm_index::build_bwt(text, prepared.suffix_array); },
                            [&] { return bwt.size() * sizeof(fm_index::BwtSymbol); });
    print_memory_row(dataset, "BWT", "-", "-", "-", 0, result);
    std::vector<fm_index::BwtSymbol>{}.swap(bwt);

    fm_index::CTable c_table{};
    result = measure_memory([&] { c_table = fm_index::build_c_table(prepared.bwt); },
                            [&] { return sizeof(c_table); });
    consume(c_table.back());
    print_memory_row(dataset, "C-table", "-", "-", "-", 0, result);

    std::unique_ptr<fm_index::CheckpointRank> rank;
    result = measure_memory(
        [&] { rank = std::make_unique<fm_index::CheckpointRank>(prepared.bwt,
                                                                 config.checkpoint_spacing); },
        [] { return std::size_t{0}; });
    result.logical_result = result.retained_heap;
    print_memory_row(dataset, "checkpoint-rank", "-", "-", "-", 0, result);
    rank.reset();

    const fm_index::FMIndex public_index(text, config.checkpoint_spacing);
    for (const QuerySet& queries : query_sets) {
        const std::string pattern_size = std::to_string(queries.pattern_size);
        const std::string distinct = std::to_string(queries.queries.size());
        const std::string profile = hit_profile(queries);
        const std::size_t matches = total_matches(queries);

        result = maximum_query_memory(queries, [&](const Query& query) {
            fm_index::SearchInterval interval{};
            return measure_memory(
                [&] { interval = fm_index::backward_search(query.pattern,
                                                            prepared.c_table, prepared.rank); },
                [&] { consume(interval.size()); return sizeof(interval); });
        });
        print_memory_row(dataset, "backward-search", pattern_size, distinct, profile, matches, result);

        result = maximum_query_memory(queries, [&](const Query& query) {
            std::vector<std::size_t> positions;
            const MemoryResult current = measure_memory(
                [&] { positions = fm_index::locate(prepared.suffix_array, query.interval); },
                [&] { return positions.size() * sizeof(std::size_t); });
            consume(positions.size());
            return current;
        });
        print_memory_row(dataset, "extract+sort", pattern_size, distinct, profile, matches, result);

        result = maximum_query_memory(queries, [&](const Query& query) {
            std::size_t count = 0;
            return measure_memory([&] { count = public_index.count(query.pattern); },
                                  [&] { consume(count); return sizeof(count); });
        });
        print_memory_row(dataset, "count()", pattern_size, distinct, profile, matches, result);

        result = maximum_query_memory(queries, [&](const Query& query) {
            std::vector<std::size_t> positions;
            const MemoryResult current = measure_memory(
                [&] { positions = public_index.locate(query.pattern); },
                [&] { return positions.size() * sizeof(std::size_t); });
            consume(positions.size());
            return current;
        });
        print_memory_row(dataset, "locate()", pattern_size, distinct, profile, matches, result);
    }
}

void run_memory(const Config& config) {
    std::cout << "Sequential FM-index benchmark: measured heap memory\n"
              << "Allocation tracker: enabled; no execution times are measured in this process.\n"
              << "Existing inputs are excluded; retained output and temporary peak are separate.\n"
              << "For opaque FM-index/rank objects, logical result bytes equal their retained heap bytes.\n"
              << "Query rows are maxima across the displayed distinct-query set.\n"
              << "Heap bytes exclude stack/static storage, process RAM and allocator overhead.\n"
              << "Hit profile means distinct queries with 0/1/2-16/>16 matches.\n\n"
              << "data\ttext_B\tcomponent\tpattern_B\tdistinct_queries\thits_0/1/few/many\t"
                 "matches_per_set\tlogical_result_B\tretained_heap_B\ttemporary_heap_B\tpeak_extra_heap_B\n";
    for (std::size_t size = config.min_text_size;;) {
        const auto datasets = make_datasets(config, size);
        for (const Dataset& dataset : datasets) run_memory_for_dataset(config, dataset);
        if (size >= config.max_text_size) break;
        size = size > std::numeric_limits<std::size_t>::max() / 2
            ? config.max_text_size : std::min(config.max_text_size, size * 2);
    }
}

#endif

} // namespace

void validate(const Config& config) {
    if (config.min_text_size == 0 || config.max_text_size < config.min_text_size) {
        throw std::invalid_argument("Text sizes must satisfy 0 < min <= max");
    }
    if (config.pattern_sizes.empty() ||
        std::any_of(config.pattern_sizes.begin(), config.pattern_sizes.end(),
                    [](std::size_t size) { return size == 0; })) {
        throw std::invalid_argument("Pattern sizes must be positive");
    }
    if (config.checkpoint_spacing == 0 || !(config.minimum_batch_seconds > 0.0)) {
        throw std::invalid_argument(
            "Checkpoint spacing and batch duration must be positive");
    }
    if (config.repeats <= 0 || config.warmups < 0) {
        throw std::invalid_argument("Repeats must be positive and warmups non-negative");
    }
    if (config.data_kind != "all" && config.data_kind != "random" &&
        config.data_kind != "natural" && config.data_kind != "repetitive") {
        throw std::invalid_argument("Data kind must be random, natural, repetitive or all");
    }
}

int run(const Config& config) {
    validate(config);
    {
        const fm_index::FMIndex warmup_index("BANANA", config.checkpoint_spacing);
        consume(static_cast<std::uint64_t>(warmup_index.count("ANA")));
    }
#ifdef BENCHMARK_MEMORY_MODE
    run_memory(config);
#else
    run_time(config);
#endif
    return 0;
}

} // namespace benchmark
