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
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iterator>
#include <iostream>
#include <limits>
#include <optional>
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

struct QueryGroup {
    std::string name;
    std::size_t pattern_size = 0;
    std::vector<const Query*> queries;
    std::size_t minimum_matches = 0;
    std::size_t maximum_matches = 0;
    std::size_t total_matches = 0;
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
    if (!config.text_file.empty()) {
        std::ifstream input(config.text_file, std::ios::binary);
        if (!input) throw std::invalid_argument("Cannot open text file: " + config.text_file);
        std::string text(size, '\0');
        input.read(text.data(), static_cast<std::streamsize>(size));
        if (input.gcount() != static_cast<std::streamsize>(size)) {
            throw std::invalid_argument("Text file is shorter than requested size");
        }
        return {{"file", std::move(text)}};
    }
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

    // Prefer absent patterns made from the actual alphabet. Mutating the first
    // byte leaves a long existing suffix for backward search to process.
    std::set<char> alphabet(text.begin(), text.end());
    std::size_t absent = 0;
    for (std::size_t attempt = 0; attempt < 256 && absent < 2; ++attempt) {
        const std::size_t start = attempt % available;
        std::string missing(text.substr(start, pattern_size));
        auto symbol = alphabet.begin();
        std::advance(symbol, static_cast<std::ptrdiff_t>(attempt % alphabet.size()));
        missing[0] = *symbol;
        if (seen.insert(missing).second && text.find(missing) == std::string_view::npos) {
            result.queries.push_back({std::move(missing), 0, {}});
            ++absent;
        }
    }
    // Also include an early-rejection case when the alphabet has a missing byte.
    // Validate against the input: file corpora may contain any of the 256 bytes.
    for (unsigned int byte = 0; byte < 256; ++byte) {
        const char symbol = static_cast<char>(byte);
        if (alphabet.count(symbol) == 0) {
            std::string missing(pattern_size, symbol);
            result.queries.push_back({std::move(missing), 0, {}});
            break;
        }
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

std::vector<QuerySet> make_public_query_sets(const Config& config, std::string_view text,
                                              const fm_index::FMIndex& index) {
    std::vector<QuerySet> sets;
    for (std::size_t length : config.pattern_sizes) {
        QuerySet set = make_query_set(text, length);
        for (const Query& query : set.queries) {
            if (index.count(query.pattern) != query.matches) {
                throw std::logic_error("Benchmark query has an inconsistent match count");
            }
        }
        if (!set.queries.empty()) sets.push_back(std::move(set));
    }
    return sets;
}

std::vector<QueryGroup> make_query_groups(const QuerySet& set) {
    std::vector<QueryGroup> groups{
        {"0 (absent)", set.pattern_size, {}, 0, 0, 0},
        {"1 (single)", set.pattern_size, {}, 0, 0, 0},
        {"2-16 (few)", set.pattern_size, {}, 0, 0, 0},
        {">16 (many)", set.pattern_size, {}, 0, 0, 0}
    };
    for (const Query& query : set.queries) {
        const std::size_t group_index = query.matches == 0 ? 0 :
            query.matches == 1 ? 1 : query.matches <= 16 ? 2 : 3;
        QueryGroup& group = groups[group_index];
        group.queries.push_back(&query);
        if (group.queries.size() == 1) {
            group.minimum_matches = query.matches;
            group.maximum_matches = query.matches;
        } else {
            group.minimum_matches = std::min(group.minimum_matches, query.matches);
            group.maximum_matches = std::max(group.maximum_matches, query.matches);
        }
        group.total_matches += query.matches;
    }
    groups.erase(std::remove_if(groups.begin(), groups.end(), [](const QueryGroup& group) {
        return group.queries.empty();
    }), groups.end());
    return groups;
}

std::string matches_per_query(const QueryGroup& group) {
    if (group.minimum_matches == group.maximum_matches) {
        return std::to_string(group.minimum_matches);
    }
    return std::to_string(group.minimum_matches) + "-" +
        std::to_string(group.maximum_matches);
}

double maximum_seconds(const Sample& sample) {
    return *std::max_element(sample.runs_seconds.begin(), sample.runs_seconds.end());
}

void print_rule(char character = '-', std::size_t width = 134) {
    std::cout << std::string(width, character) << '\n';
}

void print_dataset_title(const Dataset& dataset, std::size_t width = 134) {
    std::cout << '\n';
    print_rule('=', width);
    std::cout << "Dataset: " << dataset.name << " | text: " << dataset.text.size() << " B\n";
    print_rule('=', width);
}


struct TimedBatch { Sample sample; std::size_t queries_per_run = 0; };

struct TimeSummaryRow {
    std::string dataset;
    std::size_t text_size = 0;
    std::string operation;
    std::size_t pattern_size = 0;
    std::string hit_class;
    std::string matches;
    std::size_t distinct = 0;
    std::size_t total_matches = 0;
    std::size_t batch_size = 0;
    double median = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    bool query = false;
};

template <class Operation>
TimedBatch measure_query_batch(const Config& config, std::size_t distinct, Operation operation) {
    using Clock = std::chrono::steady_clock;
    constexpr std::size_t maximum_automatic_queries = 10'000'000;
    std::size_t count = std::max(distinct, config.queries_per_run);
    const auto run_batch = [&](std::size_t batch_size) {
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < batch_size; ++i) {
            value ^= static_cast<std::uint64_t>(operation(i));
        }
        consume(value);
        return value;
    };

    // A single extrapolation is unreliable for sub-microsecond operations:
    // first-call effects can make the calibration sample look much slower than
    // its steady state. Recheck the enlarged batch until it really reaches the
    // requested duration (or the automatic safety limit).
    for (int attempt = 0; attempt < 8; ++attempt) {
        const auto start = Clock::now();
        run_batch(count);
        const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        if (elapsed >= config.minimum_batch_seconds ||
            count >= maximum_automatic_queries) {
            break;
        }

        const double ratio = elapsed > 0.0
            ? config.minimum_batch_seconds / elapsed
            : 10.0;
        const double factor = std::max(2.0, ratio * 1.2);
        const double scaled = std::ceil(static_cast<double>(count) * factor);
        const std::size_t next = static_cast<std::size_t>(
            std::min(scaled, static_cast<double>(maximum_automatic_queries)));
        count = std::max(count + 1, next);
    }

    std::uint64_t observation = 0;
    Sample sample = measure(config,
        [&] { observation ^= run_batch(count); },
        [&] { return observation; });
    return {std::move(sample), count};
}

void print_build_time_row(std::vector<TimeSummaryRow>& summary, const Dataset& dataset,
                          std::string_view component, const Sample& sample) {
    std::cout << std::left << std::setw(28) << component << std::right
              << std::fixed << std::setprecision(3)
              << std::setw(18) << sample.median_seconds * 1e3
              << std::setw(18) << sample.minimum_seconds * 1e3
              << std::setw(18) << maximum_seconds(sample) * 1e3 << '\n';
    summary.push_back({dataset.name, dataset.text.size(), std::string(component),
        0, "", "", 0, 0, 0, sample.median_seconds * 1e3,
        sample.minimum_seconds * 1e3, maximum_seconds(sample) * 1e3, false});
}

// Patterns per count_many()/locate_many() call in the batch benchmarks: the
// group's distinct patterns repeated cyclically (borrowed, not copied), so the
// batch is large enough to be distributed over threads.
constexpr std::size_t kBatchPatterns = 4096;

std::vector<std::string_view> make_batch(const QueryGroup& group) {
    std::vector<std::string_view> batch;
    batch.reserve(kBatchPatterns);
    for (std::size_t i = 0; i < kBatchPatterns; ++i) {
        batch.emplace_back(group.queries[i % group.queries.size()]->pattern);
    }
    return batch;
}

// units_per_call: queries answered by one operation(i) call (1 for single
// queries, the batch size for count_many()/locate_many()); times are per query.
template <class Operation>
void print_query_time_row(const Config& config, std::vector<TimeSummaryRow>& summary,
                          const Dataset& dataset, const QueryGroup& group,
                          std::string_view name, Operation operation,
                          std::size_t units_per_call = 1) {
    const TimedBatch timed = measure_query_batch(config, group.queries.size(), operation);
    const double divisor = static_cast<double>(timed.queries_per_run) *
                           static_cast<double>(units_per_call);
    std::cout << std::left << std::setw(18) << name << std::right
              << std::setw(10) << group.pattern_size
              << std::setw(15) << group.name
              << std::setw(10) << group.queries.size()
              << std::setw(13) << matches_per_query(group)
              << std::setw(13) << group.total_matches
              << std::setw(13) << timed.queries_per_run * units_per_call
              << std::fixed << std::setprecision(3)
              << std::setw(14) << timed.sample.median_seconds * 1e6 / divisor
              << std::setw(14) << timed.sample.minimum_seconds * 1e6 / divisor
              << std::setw(14) << maximum_seconds(timed.sample) * 1e6 / divisor << '\n';
    summary.push_back({dataset.name, dataset.text.size(), std::string(name),
        group.pattern_size, group.name, matches_per_query(group), group.queries.size(),
        group.total_matches, timed.queries_per_run * units_per_call,
        timed.sample.median_seconds * 1e6 / divisor,
        timed.sample.minimum_seconds * 1e6 / divisor,
        maximum_seconds(timed.sample) * 1e6 / divisor, true});
}

void run_time_for_dataset(const Config& config, const Dataset& dataset,
                          std::vector<TimeSummaryRow>& summary) {
    const std::string_view text(dataset.text);
    PreparedIndex prepared(text, config.checkpoint_spacing);
    const std::vector<QuerySet> query_sets = make_query_sets(config, text, prepared);

    print_dataset_title(dataset);
    std::cout << "Measured execution time - construction\n";
    print_rule();
    std::cout << std::left << std::setw(28) << "Component" << std::right
              << std::setw(18) << "Median [ms]"
              << std::setw(18) << "Minimum [ms]"
              << std::setw(18) << "Maximum [ms]" << '\n';
    print_rule();

    std::optional<fm_index::FMIndex> full_index;
    Sample sample = measure(config,
        [&] { full_index.emplace(text, config.checkpoint_spacing); },
        [&] { const auto value = full_index->size(); full_index.reset(); return value; });
    print_build_time_row(summary, dataset, "FM-index", sample);

    std::vector<std::size_t> suffix_array;
    sample = measure(config,
        [&] { suffix_array = fm_index::build_suffix_array(text); },
        [&] { const auto value = suffix_array.size();
              std::vector<std::size_t>{}.swap(suffix_array); return value; });
    print_build_time_row(summary, dataset, "suffix-array", sample);

    std::vector<fm_index::BwtSymbol> bwt;
    sample = measure(config,
        [&] { bwt = fm_index::build_bwt(text, prepared.suffix_array); },
        [&] { const auto value = bwt.size();
              std::vector<fm_index::BwtSymbol>{}.swap(bwt); return value; });
    print_build_time_row(summary, dataset, "BWT", sample);

    fm_index::CTable c_table{};
    sample = measure(config,
        [&] { c_table = fm_index::build_c_table(prepared.bwt); },
        [&] { return c_table.back(); });
    print_build_time_row(summary, dataset, "C-table", sample);

    std::vector<std::vector<fm_index::BwtSymbol>> rank_inputs(
        static_cast<std::size_t>(config.warmups + config.repeats), prepared.bwt);
    std::size_t input_index = 0;
    std::optional<fm_index::CheckpointRank> rank;
    sample = measure(config,
        [&] { rank.emplace(
                  std::move(rank_inputs[input_index++]), config.checkpoint_spacing); },
        [&] { const auto value = rank->checkpoint_count(); rank.reset(); return value; });
    print_build_time_row(summary, dataset, "checkpoint-rank", sample);

    print_rule();
    std::cout << "\nMeasured execution time - queries\n";
    print_rule();
    std::cout << std::left << std::setw(18) << "Operation" << std::right
              << std::setw(10) << "Pattern B"
              << std::setw(15) << "Hit class"
              << std::setw(10) << "Distinct"
              << std::setw(13) << "Hits/query"
              << std::setw(13) << "Total hits"
              << std::setw(13) << "Batch"
              << std::setw(14) << "Median us/q"
              << std::setw(14) << "Min us/q"
              << std::setw(14) << "Max us/q" << '\n';
    print_rule();

    const TimedBatch rank_queries = measure_query_batch(config,
        std::min<std::size_t>(prepared.bwt.size(), 257), [&](std::size_t i) {
            const auto symbol = prepared.bwt[i % prepared.bwt.size()];
            const std::size_t end = (i * 104729U) % (prepared.rank.size() + 1);
            return prepared.rank.rank(symbol, end);
        });
    const double rank_divisor = static_cast<double>(rank_queries.queries_per_run);
    std::cout << std::left << std::setw(18) << "rank()" << std::right
              << std::setw(10) << "-" << std::setw(15) << "-"
              << std::setw(10) << "-" << std::setw(13) << "-"
              << std::setw(13) << "-" << std::setw(13) << rank_queries.queries_per_run
              << std::fixed << std::setprecision(3)
              << std::setw(14) << rank_queries.sample.median_seconds * 1e6 / rank_divisor
              << std::setw(14) << rank_queries.sample.minimum_seconds * 1e6 / rank_divisor
              << std::setw(14) << maximum_seconds(rank_queries.sample) * 1e6 / rank_divisor << '\n';
    summary.push_back({dataset.name, dataset.text.size(), "rank()", 0, "", "", 0, 0,
        rank_queries.queries_per_run,
        rank_queries.sample.median_seconds * 1e6 / rank_divisor,
        rank_queries.sample.minimum_seconds * 1e6 / rank_divisor,
        maximum_seconds(rank_queries.sample) * 1e6 / rank_divisor, true});

    const fm_index::FMIndex public_index(text, config.checkpoint_spacing);
    for (const QuerySet& query_set : query_sets) {
        for (const QueryGroup& group : make_query_groups(query_set)) {
            print_query_time_row(config, summary, dataset, group,
                "backward-search", [&](std::size_t i) {
                const Query& query = *group.queries[i % group.queries.size()];
                return fm_index::backward_search(
                    query.pattern, prepared.c_table, prepared.rank).size();
            });
            print_query_time_row(config, summary, dataset, group,
                "extract+sort", [&](std::size_t i) {
                const Query& query = *group.queries[i % group.queries.size()];
                return fm_index::locate(prepared.suffix_array, query.interval).size();
            });
            print_query_time_row(config, summary, dataset, group, "count()", [&](std::size_t i) {
                const Query& query = *group.queries[i % group.queries.size()];
                return public_index.count(query.pattern);
            });
            print_query_time_row(config, summary, dataset, group, "locate()", [&](std::size_t i) {
                const Query& query = *group.queries[i % group.queries.size()];
                return public_index.locate(query.pattern).size();
            });
            // Batch API: one call answers kBatchPatterns patterns; times are per pattern.
            const std::vector<std::string_view> batch = make_batch(group);
            print_query_time_row(config, summary, dataset, group, "count_many()",
                [&](std::size_t) {
                    const auto counts = public_index.count_many(batch);
                    return counts.empty() ? 0U : counts.front() + counts.back();
                }, batch.size());
            print_query_time_row(config, summary, dataset, group, "locate_many()",
                [&](std::size_t) {
                    const auto positions = public_index.locate_many(batch);
                    return positions.empty() ? 0U : positions.front().size() + positions.back().size();
                }, batch.size());
        }
    }
    print_rule();
}

void print_time_comparison_summary(const std::vector<TimeSummaryRow>& summary) {
    std::cout << "\n\nFINAL COMPARISON SUMMARY BY INPUT CLASS\n"
              << "Use rows with identical text/pattern/hit-class fields when calculating speedup.\n";
    for (std::string_view dataset : {"random", "natural", "repetitive", "file"}) {
        const bool present = std::any_of(summary.begin(), summary.end(), [&](const auto& row) {
            return row.dataset == dataset;
        });
        if (!present) continue;

        std::cout << '\n';
        print_rule('=');
        std::cout << "Input class: " << dataset << '\n';
        print_rule('=');
        std::cout << "Construction [ms]\n";
        print_rule();
        std::cout << std::left << std::setw(22) << "Component" << std::right
                  << std::setw(12) << "Text B" << std::setw(16) << "Median"
                  << std::setw(16) << "Minimum" << std::setw(16) << "Maximum" << '\n';
        print_rule();
        for (const TimeSummaryRow& row : summary) {
            if (row.dataset != dataset || row.query) continue;
            std::cout << std::left << std::setw(22) << row.operation << std::right
                      << std::setw(12) << row.text_size << std::fixed << std::setprecision(3)
                      << std::setw(16) << row.median << std::setw(16) << row.minimum
                      << std::setw(16) << row.maximum << '\n';
        }

        print_rule();
        std::cout << "Queries [us/query]\n";
        print_rule();
        std::cout << std::left << std::setw(18) << "Operation" << std::right
                  << std::setw(10) << "Text B" << std::setw(10) << "Pattern B"
                  << std::setw(15) << "Hit class" << std::setw(13) << "Hits/query"
                  << std::setw(10) << "Distinct" << std::setw(13) << "Batch"
                  << std::setw(14) << "Median" << std::setw(14) << "Minimum"
                  << std::setw(14) << "Maximum" << '\n';
        print_rule();
        for (const TimeSummaryRow& row : summary) {
            if (row.dataset != dataset || !row.query) continue;
            std::cout << std::left << std::setw(18) << row.operation << std::right
                      << std::setw(10) << row.text_size
                      << std::setw(10) << (row.pattern_size == 0 ? "-" : std::to_string(row.pattern_size))
                      << std::setw(15) << (row.hit_class.empty() ? "-" : row.hit_class)
                      << std::setw(13) << (row.matches.empty() ? "-" : row.matches)
                      << std::setw(10) << (row.distinct == 0 ? "-" : std::to_string(row.distinct))
                      << std::setw(13) << row.batch_size << std::fixed << std::setprecision(3)
                      << std::setw(14) << row.median << std::setw(14) << row.minimum
                      << std::setw(14) << row.maximum << '\n';
        }
        print_rule();
    }
}

void run_compact_time(const Config& config, const Dataset& dataset) {
    print_dataset_title(dataset, 108);
    std::optional<fm_index::FMIndex> index;
    const Sample build = measure(config,
        [&] { index.emplace(dataset.text, config.checkpoint_spacing); },
        [&] { const auto size = index->size(); index.reset(); return size; });
    std::cout << "FM-index construction [ms]: median=" << std::fixed << std::setprecision(3)
              << build.median_seconds * 1e3 << " min=" << build.minimum_seconds * 1e3
              << " max=" << maximum_seconds(build) * 1e3 << '\n';
    index.emplace(dataset.text, config.checkpoint_spacing);
    const auto sets = make_public_query_sets(config, dataset.text, *index);
    if (sets.empty()) {
        std::cout << "No query rows: all requested patterns are longer than this text.\n";
        return;
    }
    std::cout << "Query times [us/query]: median (min/max); batch sizes are count/locate.\n"
              << std::left << std::setw(10) << "Pattern B" << std::setw(15) << "Hit class"
              << std::setw(12) << "Hits/query" << std::setw(10) << "Distinct"
              << "count median (min/max) | locate median (min/max) | batches\n";
    for (const auto& set : sets) {
        for (const auto& group : make_query_groups(set)) {
            const auto count = measure_query_batch(config, group.queries.size(), [&](std::size_t i) {
                return index->count(group.queries[i % group.queries.size()]->pattern);
            });
            const auto locate = measure_query_batch(config, group.queries.size(), [&](std::size_t i) {
                return index->locate(group.queries[i % group.queries.size()]->pattern).size();
            });
            const auto print_time = [](const TimedBatch& batch) {
                const double scale = 1e6 / static_cast<double>(batch.queries_per_run);
                std::cout << batch.sample.median_seconds * scale << " ("
                          << batch.sample.minimum_seconds * scale << "/"
                          << maximum_seconds(batch.sample) * scale << ")";
            };
            std::cout << std::left << std::setw(10) << group.pattern_size
                      << std::setw(15) << group.name << std::setw(12) << matches_per_query(group)
                      << std::setw(10) << group.queries.size();
            print_time(count);
            std::cout << " | ";
            print_time(locate);
            std::cout << " | " << count.queries_per_run << "/" << locate.queries_per_run << '\n';
        }
    }
}

std::vector<TimeSummaryRow> run_time(const Config& config) {
    std::cout << "Sequential FM-index benchmark: measured execution time\n"
              << "Allocator: instrumented (heap tracking enabled); clock: steady_clock; warmups="
              << config.warmups << ", repeats=" << config.repeats
              << ", minimum query batch=" << config.minimum_batch_seconds * 1e3 << " ms\n"
              << "Inputs and query sets are prepared before timed regions. Build-result destruction is untimed.\n"
              << "Batched extract+sort and locate() include destruction of each returned vector.\n"
              << "Generated datasets and query sets are deterministic for repeatable comparisons.\n"
              << "Queries are reported separately for 0, 1, 2-16 and >16 matches.\n";

    std::vector<TimeSummaryRow> summary;
    for (std::size_t size = config.min_text_size;;) {
        const auto datasets = make_datasets(config, size);
        for (const Dataset& dataset : datasets) {
            if (config.detailed) run_time_for_dataset(config, dataset, summary);
            else run_compact_time(config, dataset);
        }
        if (size >= config.max_text_size) break;
        size = size > std::numeric_limits<std::size_t>::max() / 2
            ? config.max_text_size : std::min(config.max_text_size, size * 2);
    }
    if (!config.report_tsv.empty()) {
        std::ofstream report(config.report_tsv);
        report.exceptions(std::ios::failbit | std::ios::badbit);
        report << "Dataset\tTextBytes\tOperation\tPatternBytes\tHitClass\tHits\tDistinct\tBatch\tUnit\tMedian\tMinimum\tMaximum\n";
        report << std::setprecision(12);
        for (const auto& row : summary) {
            report << row.dataset << '\t' << row.text_size << '\t' << row.operation << '\t'
                   << row.pattern_size << '\t' << row.hit_class << '\t' << row.matches << '\t'
                   << row.distinct << '\t' << row.batch_size << '\t' << (row.query ? "us/query" : "ms")
                   << '\t' << row.median << '\t' << row.minimum << '\t' << row.maximum << '\n';
        }
    }
    if (config.detailed) print_time_comparison_summary(summary);
    return summary;
}


std::size_t positive_difference(std::size_t high, std::size_t low) noexcept {
    return high >= low ? high - low : 0;
}

struct MemoryResult {
    std::size_t retained_heap = 0;
    std::size_t peak_extra_heap = 0;
    std::size_t temporary_heap = 0;
    std::size_t logical_result = 0;
};

struct MemorySummaryRow {
    std::string dataset;
    std::size_t text_size = 0;
    std::string operation;
    std::string pattern_size;
    std::string hit_class;
    std::string matches;
    std::string distinct;
    std::string total_matches;
    MemoryResult result;
    bool query = false;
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

void print_memory_row(std::vector<MemorySummaryRow>& summary, const Dataset& dataset,
                      std::string_view component, std::string_view pattern_size,
                      std::string_view group, std::string_view distinct,
                      std::string_view matches, std::string_view total_matches,
                      const MemoryResult& result, bool query) {
    std::cout << std::left << std::setw(18) << component << std::right
              << std::setw(10) << pattern_size
              << std::setw(15) << group
              << std::setw(10) << distinct
              << std::setw(13) << matches
              << std::setw(13) << total_matches
              << std::setw(18) << result.logical_result
              << std::setw(18) << result.retained_heap
              << std::setw(18) << result.temporary_heap
              << std::setw(18) << result.peak_extra_heap << '\n';
    summary.push_back({dataset.name, dataset.text.size(), std::string(component),
        std::string(pattern_size), std::string(group), std::string(matches),
        std::string(distinct), std::string(total_matches), result, query});
}

template <class Operation>
MemoryResult maximum_query_memory(const QueryGroup& group, Operation operation) {
    MemoryResult maximum{};
    for (const Query* query : group.queries) {
        const MemoryResult current = operation(*query);
        maximum.retained_heap = std::max(maximum.retained_heap, current.retained_heap);
        maximum.peak_extra_heap = std::max(maximum.peak_extra_heap, current.peak_extra_heap);
        maximum.temporary_heap = std::max(maximum.temporary_heap, current.temporary_heap);
        maximum.logical_result = std::max(maximum.logical_result, current.logical_result);
    }
    return maximum;
}

void run_memory_for_dataset(const Config& config, const Dataset& dataset,
                            std::vector<MemorySummaryRow>& summary) {
    const std::string_view text(dataset.text);
    PreparedIndex prepared(text, config.checkpoint_spacing);
    const std::vector<QuerySet> query_sets = make_query_sets(config, text, prepared);

    print_dataset_title(dataset, 151);
    std::cout << "Measured heap memory - construction\n";
    print_rule('-', 151);
    std::cout << std::left << std::setw(18) << "Component" << std::right
              << std::setw(10) << "Pattern B"
              << std::setw(15) << "Hit class"
              << std::setw(10) << "Distinct"
              << std::setw(13) << "Hits/query"
              << std::setw(13) << "Total hits"
              << std::setw(18) << "Logical out [B]"
              << std::setw(18) << "Retained [B]"
              << std::setw(18) << "Temporary [B]"
              << std::setw(18) << "Peak extra [B]" << '\n';
    print_rule('-', 151);

    std::optional<fm_index::FMIndex> full_index;
    MemoryResult result = measure_memory(
        [&] { full_index.emplace(text, config.checkpoint_spacing); },
        [] { return std::size_t{0}; });
    result.logical_result = result.retained_heap + sizeof(fm_index::FMIndex);
    print_memory_row(summary, dataset, "FM-index", "-", "-", "-", "-", "-", result, false);
    full_index.reset();

    std::vector<std::size_t> suffix_array;
    result = measure_memory([&] { suffix_array = fm_index::build_suffix_array(text); },
                            [&] { return suffix_array.size() * sizeof(std::size_t); });
    print_memory_row(
        summary, dataset, "suffix-array", "-", "-", "-", "-", "-", result, false);
    std::vector<std::size_t>{}.swap(suffix_array);

    std::vector<fm_index::BwtSymbol> bwt;
    result = measure_memory([&] { bwt = fm_index::build_bwt(text, prepared.suffix_array); },
                            [&] { return bwt.size() * sizeof(fm_index::BwtSymbol); });
    print_memory_row(summary, dataset, "BWT", "-", "-", "-", "-", "-", result, false);
    std::vector<fm_index::BwtSymbol>{}.swap(bwt);

    fm_index::CTable c_table{};
    result = measure_memory([&] { c_table = fm_index::build_c_table(prepared.bwt); },
                            [&] { return sizeof(c_table); });
    consume(c_table.back());
    print_memory_row(summary, dataset, "C-table", "-", "-", "-", "-", "-", result, false);

    std::optional<fm_index::CheckpointRank> rank;
    result = measure_memory(
        [&] { rank.emplace(prepared.bwt, config.checkpoint_spacing); },
        [] { return std::size_t{0}; });
    result.logical_result = result.retained_heap + sizeof(fm_index::CheckpointRank);
    print_memory_row(
        summary, dataset, "checkpoint-rank", "-", "-", "-", "-", "-", result, false);
    rank.reset();

    print_rule('-', 151);
    std::cout << "\nMeasured heap memory - queries (maximum per hit-class group)\n";
    print_rule('-', 151);
    std::cout << std::left << std::setw(18) << "Operation" << std::right
              << std::setw(10) << "Pattern B"
              << std::setw(15) << "Hit class"
              << std::setw(10) << "Distinct"
              << std::setw(13) << "Hits/query"
              << std::setw(13) << "Total hits"
              << std::setw(18) << "Logical out [B]"
              << std::setw(18) << "Retained [B]"
              << std::setw(18) << "Temporary [B]"
              << std::setw(18) << "Peak extra [B]" << '\n';
    print_rule('-', 151);

    MemoryResult rank_memory{};
    for (std::size_t i = 0; i < std::min<std::size_t>(prepared.bwt.size(), 257); ++i) {
        std::size_t count = 0;
        const auto current = measure_memory(
            [&] { count = prepared.rank.rank(prepared.bwt[i],
                      (i * 104729U) % (prepared.rank.size() + 1)); },
            [&] { consume(count); return sizeof(count); });
        rank_memory.retained_heap = std::max(rank_memory.retained_heap, current.retained_heap);
        rank_memory.peak_extra_heap = std::max(rank_memory.peak_extra_heap, current.peak_extra_heap);
        rank_memory.temporary_heap = std::max(rank_memory.temporary_heap, current.temporary_heap);
        rank_memory.logical_result = current.logical_result;
    }
    print_memory_row(summary, dataset, "rank()", "0", "", "0", "", "", rank_memory, true);

    const fm_index::FMIndex public_index(text, config.checkpoint_spacing);
    for (const QuerySet& query_set : query_sets) {
        for (const QueryGroup& group : make_query_groups(query_set)) {
            const std::string pattern_size = std::to_string(group.pattern_size);
            const std::string distinct = std::to_string(group.queries.size());
            const std::string matches = matches_per_query(group);
            const std::string total = std::to_string(group.total_matches);

            result = maximum_query_memory(group, [&](const Query& query) {
                fm_index::SearchInterval interval{};
                return measure_memory(
                    [&] { interval = fm_index::backward_search(
                              query.pattern, prepared.c_table, prepared.rank); },
                    [&] { consume(interval.size()); return sizeof(interval); });
            });
            print_memory_row(summary, dataset, "backward-search", pattern_size,
                group.name, distinct, matches, total, result, true);

            result = maximum_query_memory(group, [&](const Query& query) {
                std::vector<std::size_t> positions;
                const MemoryResult current = measure_memory(
                    [&] { positions = fm_index::locate(
                              prepared.suffix_array, query.interval); },
                    [&] { return positions.size() * sizeof(std::size_t); });
                consume(positions.size());
                return current;
            });
            print_memory_row(summary, dataset, "extract+sort", pattern_size,
                group.name, distinct, matches, total, result, true);

            result = maximum_query_memory(group, [&](const Query& query) {
                std::size_t count = 0;
                return measure_memory([&] { count = public_index.count(query.pattern); },
                                      [&] { consume(count); return sizeof(count); });
            });
            print_memory_row(summary, dataset, "count()", pattern_size,
                group.name, distinct, matches, total, result, true);

            result = maximum_query_memory(group, [&](const Query& query) {
                std::vector<std::size_t> positions;
                const MemoryResult current = measure_memory(
                    [&] { positions = public_index.locate(query.pattern); },
                    [&] { return positions.size() * sizeof(std::size_t); });
                consume(positions.size());
                return current;
            });
            print_memory_row(summary, dataset, "locate()", pattern_size,
                group.name, distinct, matches, total, result, true);

            // One batch call (kBatchPatterns patterns); values are for the whole call.
            const std::vector<std::string_view> batch = make_batch(group);
            {
                std::vector<std::size_t> counts;
                result = measure_memory(
                    [&] { counts = public_index.count_many(batch); },
                    [&] { consume(counts.size()); return counts.size() * sizeof(std::size_t); });
                print_memory_row(summary, dataset, "count_many()", pattern_size,
                    group.name, distinct, matches, total, result, true);
            }
            {
                std::vector<std::vector<std::size_t>> positions;
                result = measure_memory(
                    [&] { positions = public_index.locate_many(batch); },
                    [&] {
                        std::size_t bytes = 0;
                        for (const auto& entry : positions) bytes += entry.size() * sizeof(std::size_t);
                        consume(positions.size());
                        return bytes;
                    });
                print_memory_row(summary, dataset, "locate_many()", pattern_size,
                    group.name, distinct, matches, total, result, true);
            }
        }
    }
    print_rule('-', 151);
}

void print_memory_comparison_summary(const std::vector<MemorySummaryRow>& summary) {
    std::cout << "\n\nFINAL MEMORY SUMMARY BY INPUT CLASS\n"
              << "All values are bytes; compare rows with identical input fields.\n";
    for (std::string_view dataset : {"random", "natural", "repetitive", "file"}) {
        const bool present = std::any_of(summary.begin(), summary.end(), [&](const auto& row) {
            return row.dataset == dataset;
        });
        if (!present) continue;

        std::cout << '\n';
        print_rule('=', 151);
        std::cout << "Input class: " << dataset << '\n';
        print_rule('=', 151);
        std::cout << std::left << std::setw(18) << "Operation" << std::right
                  << std::setw(10) << "Text B" << std::setw(10) << "Pattern B"
                  << std::setw(15) << "Hit class" << std::setw(13) << "Hits/query"
                  << std::setw(10) << "Distinct" << std::setw(18) << "Logical out"
                  << std::setw(18) << "Retained heap" << std::setw(18) << "Temporary"
                  << std::setw(18) << "Peak extra" << '\n';
        print_rule('-', 151);
        for (const MemorySummaryRow& row : summary) {
            if (row.dataset != dataset) continue;
            std::cout << std::left << std::setw(18) << row.operation << std::right
                      << std::setw(10) << row.text_size << std::setw(10) << row.pattern_size
                      << std::setw(15) << row.hit_class << std::setw(13) << row.matches
                      << std::setw(10) << row.distinct
                      << std::setw(18) << row.result.logical_result
                      << std::setw(18) << row.result.retained_heap
                      << std::setw(18) << row.result.temporary_heap
                      << std::setw(18) << row.result.peak_extra_heap << '\n';
        }
        print_rule('-', 151);
    }
}

void run_compact_memory(const Config& config, const Dataset& dataset) {
    std::optional<fm_index::FMIndex> index;
    const MemoryResult result = measure_memory(
        [&] { index.emplace(dataset.text, config.checkpoint_spacing); },
        [] { return std::size_t{0}; });
    constexpr double mib = 1024.0 * 1024.0;
    std::cout << std::left << std::setw(14) << dataset.name << std::right
              << std::setw(12) << dataset.text.size() << std::fixed << std::setprecision(3)
              << std::setw(16) << static_cast<double>(result.retained_heap) / mib
              << std::setw(14) << static_cast<double>(result.retained_heap) /
                                     static_cast<double>(dataset.text.size())
              << std::setw(16) << static_cast<double>(result.peak_extra_heap) / mib
              << std::setw(16) << static_cast<double>(result.temporary_heap) / mib << '\n';
    consume(index->size());
}

std::vector<MemorySummaryRow> run_memory(const Config& config) {
    std::cout << "Sequential FM-index benchmark: measured heap memory\n"
              << "Allocation tracker: enabled; memory measurement pass.\n"
              << "Existing inputs are excluded; retained output and temporary peak are separate.\n"
              << "Heap bytes exclude stack/static storage, process RAM and allocator overhead.\n";
    if (config.detailed) {
        std::cout << "For FM-index/rank, logical output includes the object plus its retained heap.\n"
                  << "Query rows are maxima within each displayed hit-class group.\n";
    }
    if (!config.detailed) {
        std::cout << "FM-index construction; B/B = retained heap / input bytes.\n"
                  << std::left << std::setw(14) << "Dataset" << std::right
                  << std::setw(12) << "Text B" << std::setw(16) << "Retained MiB"
                  << std::setw(14) << "B/B" << std::setw(16) << "Peak MiB"
                  << std::setw(16) << "Temporary MiB" << '\n';
    }
    std::vector<MemorySummaryRow> summary;
    for (std::size_t size = config.min_text_size;;) {
        const auto datasets = make_datasets(config, size);
        for (const Dataset& dataset : datasets) {
            if (config.detailed) run_memory_for_dataset(config, dataset, summary);
            else run_compact_memory(config, dataset);
        }
        if (size >= config.max_text_size) break;
        size = size > std::numeric_limits<std::size_t>::max() / 2
            ? config.max_text_size : std::min(config.max_text_size, size * 2);
    }
    if (!config.memory_report_tsv.empty()) {
        std::ofstream report(config.memory_report_tsv);
        report.exceptions(std::ios::failbit | std::ios::badbit);
        report << "Dataset\tTextBytes\tOperation\tPatternBytes\tHitClass\tHits\tDistinct\tRetainedBytes\tPeakBytes\tTemporaryBytes\tLogicalBytes\n";
        for (const auto& row : summary) {
            report << row.dataset << '\t' << row.text_size << '\t' << row.operation << '\t'
                   << (row.query ? row.pattern_size : "0") << '\t'
                   << (row.query ? row.hit_class : "") << '\t'
                   << (row.query ? row.matches : "") << '\t'
                   << (row.query ? row.distinct : "0") << '\t'
                   << row.result.retained_heap << '\t' << row.result.peak_extra_heap << '\t'
                   << row.result.temporary_heap << '\t' << row.result.logical_result << '\n';
        }
    }
    if (config.detailed) print_memory_comparison_summary(summary);
    return summary;
}


using Cells = std::vector<std::string>;

std::string decimal(double value) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(3) << value;
    return out.str();
}

void table(const Cells& header, const std::vector<Cells>& rows) {
    std::vector<std::size_t> widths;
    for (const auto& cell : header) widths.push_back(cell.size());
    for (const auto& row : rows)
        for (std::size_t i = 0; i < row.size(); ++i)
            widths[i] = std::max(widths[i], row[i].size());
    const auto border = [&] {
        for (auto width : widths) std::cout << '+' << std::string(width + 2, '-');
        std::cout << "+\n";
    };
    const auto line = [&](const Cells& cells) {
        for (std::size_t i = 0; i < cells.size(); ++i)
            std::cout << "| " << cells[i] << std::string(widths[i] - cells[i].size(), ' ') << ' ';
        std::cout << "|\n";
    };
    border();
    line(header);
    border();
    for (const auto& row : rows) line(row);
    border();
}

void combined_tables(const std::vector<TimeSummaryRow>& times,
                     const std::vector<MemorySummaryRow>& memory) {
    std::cout << "\nFM-INDEX - TOTAL MEASUREMENTS\n";
    for (std::string_view op : {"FM-index", "count()", "locate()", "suffix-array", "BWT",
                                "C-table", "checkpoint-rank", "rank()", "backward-search", "extract+sort",
                                "count_many()", "locate_many()"}) {
        if (op == "suffix-array") std::cout << "\nINDIVIDUAL ALGORITHMS\n";
        std::cout << '\n' << op << '\n';
        Cells header;
        std::vector<Cells> rows;
        for (const auto& t : times) {
            if (t.operation != op) continue;
            const auto it = std::find_if(memory.begin(), memory.end(), [&](const auto& m) {
                return t.dataset == m.dataset && t.text_size == m.text_size && t.operation == m.operation &&
                    t.query == m.query && (!t.query || (std::to_string(t.pattern_size) == m.pattern_size &&
                                                       t.hit_class == m.hit_class));
            });
            if (it == memory.end()) throw std::logic_error("Missing heap measurement for " + t.operation);
            if (header.empty()) {
                header = {"Dataset", "Text (B)"};
                if (t.query) header.insert(header.end(), {"Pattern (B)", "Hit class", "Hits/query", "Distinct", "Batch"});
                const std::string unit = t.query ? " (us/query)" : " (ms)";
                for (std::string label : {"Median", "Min", "Max"}) header.push_back(label + unit);
                header.push_back(t.query ? "Retained (B)" : "Retained (MiB)");
                header.push_back(t.query ? "Peak (B)" : "Peak (MiB)");
                if (op == "FM-index") header.push_back("Index/text (B/B)");
            }
            Cells row{t.dataset, std::to_string(t.text_size)};
            if (t.query) row.insert(row.end(), {std::to_string(t.pattern_size), t.hit_class, t.matches,
                                                std::to_string(t.distinct), std::to_string(t.batch_size)});
            row.insert(row.end(), {decimal(t.median), decimal(t.minimum), decimal(t.maximum)});
            for (auto bytes : {it->result.retained_heap, it->result.peak_extra_heap})
                row.push_back(t.query ? std::to_string(bytes) : decimal(static_cast<double>(bytes) / 1048576.0));
            if (op == "FM-index")
                row.push_back(decimal(static_cast<double>(it->result.retained_heap) / static_cast<double>(t.text_size)));
            rows.push_back(std::move(row));
        }
        if (rows.empty()) std::cout << "No matching queries for this input.\n";
        else table(header, rows);
    }
    std::cout << "Query heap values are maxima per hit group. Heap excludes stack and process overhead.\n";
}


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
    if (!config.text_file.empty()) {
        std::ifstream input(config.text_file, std::ios::binary | std::ios::ate);
        if (!input || input.tellg() < 0 ||
            static_cast<std::uintmax_t>(input.tellg()) < config.max_text_size) {
            throw std::invalid_argument("Text file must be readable and contain at least --max bytes");
        }
        std::cout << "Corpus: " << config.text_file << " (exact prefixes, no repetition)\n";
    }
    std::cout << "Mode: " << "combined"
              << " | text bytes: " << config.min_text_size << ".." << config.max_text_size
              << " (doubling) | checkpoint: " << config.checkpoint_spacing << " | patterns:";
    for (auto length : config.pattern_sizes) std::cout << ' ' << length;
    std::cout << "\nNatural synthetic input repeats a short paragraph; use --text-file for a real corpus.\n";
    {
        const fm_index::FMIndex warmup_index("BANANA", config.checkpoint_spacing);
        consume(static_cast<std::uint64_t>(warmup_index.count("ANA")));
    }
    Config report = config;
    report.detailed = true;
    const auto parent = std::filesystem::path("build") / "benchmark-results";
    std::filesystem::create_directories(parent);
    auto id = std::chrono::system_clock::now().time_since_epoch().count();
    auto directory = parent / std::to_string(id);
    while (!std::filesystem::create_directory(directory)) directory = parent / std::to_string(++id);
    if (report.report_tsv.empty()) report.report_tsv = (directory / "time.tsv").string();
    if (report.memory_report_tsv.empty()) report.memory_report_tsv = (directory / "memory.tsv").string();
    std::ofstream log(directory / "benchmark.log");
    if (!log) throw std::runtime_error("Cannot open benchmark log");
    std::cout << "Measuring time and heap memory...\n" << std::flush;
    std::vector<TimeSummaryRow> times;
    std::vector<MemorySummaryRow> memory;
    auto* console = std::cout.rdbuf(log.rdbuf());
    try {
        times = run_time(report);
        memory = run_memory(report);
    } catch (...) {
        std::cout.rdbuf(console);
        throw;
    }
    std::cout.rdbuf(console);
    combined_tables(times, memory);
    std::cout << "Raw measurements and configuration log: " << directory.string() << '\n';
    return 0;
}

} // namespace benchmark
