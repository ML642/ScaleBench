#include "Optimize.hpp"
#include "BenchmarkRunner.hpp"
#include "Docker/Container.hpp"

#include <algorithm>
#include <span>
#include <string_view>
#include <stdexcept>
#include <deque>
#include <iomanip>
#include <iostream>

namespace scalebench {
namespace {

double median(std::vector<double> samples) {
    std::sort(samples.begin(), samples.end());
    const auto mid = samples.size() / 2;
    return (samples[(samples.size() - 1) / 2] + samples[mid]) / 2;
}

struct Series {
    Strategy strategy;
    const char* name;
    std::vector<double> p95{};
    int failed = 0;
    int unsent = 0;
    int overlapping = 0;
    int loaded_rounds = 0;

    void record(const Trial& trial) {
        p95.push_back(trial.result.p95);
        failed += trial.result.failed;
        unsent += trial.result.unsent;
        overlapping += trial.overlapping;
        // A handful of concurrent arrivals can just be scheduler jitter.
        if (trial.result.completed >= 100 && 10 * trial.overlapping >= trial.result.completed)
            ++loaded_rounds;
    }
};

std::vector<Series> select_strategies(const Options& options) {
    struct Entry {
        std::string_view key;
        Strategy strategy;
        const char* name;
        bool weighted = false;
    };
    constexpr Entry catalog[] = {
        {"rr", Strategy::RoundRobin, "Round Robin"},
        {"least", Strategy::LeastRequests, "Least Requests"},
        {"p2c", Strategy::PowerOfTwo, "Power of Two"},
        {"random", Strategy::Random, "Random"},
        {"shuffle", Strategy::Shuffle, "Shuffle"},
        {"ewma", Strategy::LatencyEwma, "Latency EWMA"},
        {"wrr", Strategy::WeightedRoundRobin, "Weighted RR", true},
        {"wleast", Strategy::WeightedLeastRequests, "Weighted Least", true}
    };

    std::vector<Series> selected;
    if (options.strategies.empty()) {
        for (const auto& entry : catalog)
            if (!entry.weighted || !options.weights.empty())
                selected.push_back({entry.strategy, entry.name});
    } else {
        for (const auto& key : options.strategies) {
            auto entry = std::ranges::find(catalog, key, &Entry::key);
            if (entry == std::end(catalog)) throw std::invalid_argument("Unknown strategy: " + key);
            if (entry->weighted && options.weights.empty())
                throw std::invalid_argument(key + " requires --weights");
            if (std::ranges::find(selected, entry->strategy, &Series::strategy) != selected.end())
                throw std::invalid_argument("Duplicate strategy: " + key);
            selected.push_back({entry->strategy, entry->name});
        }
    }
    if (selected.size() < 2) throw std::invalid_argument("Select at least two strategies");
    return selected;
}

bool summarize(std::span<const Series> series) {
    std::vector<const Series*> eligible;
    std::cout << "\nStrategy             Median P95 ms   Failed   Unsent   Overlapping\n";
    for (const auto& s : series) {
        std::cout << std::left << std::setw(21) << s.name << std::right
                  << std::setw(13) << median(s.p95) << std::setw(9) << s.failed
                  << std::setw(9) << s.unsent << std::setw(14) << s.overlapping << '\n';
        if (!s.failed && !s.unsent) {
            eligible.push_back(&s);
        }
    }
    std::sort(eligible.begin(), eligible.end(), [](auto a, auto b) {
        return median(a->p95) < median(b->p95);
    });
    if (eligible.empty()) {
        std::cout << "No recommendation: every strategy failed or missed requests.\n";
        return false;
    }
    const auto& best = *eligible.front();
    if (eligible.size() == 1) {
        std::cout << "Only strategy to complete the load without errors: " << best.name << '\n';
    } else if (best.p95.size() < 3) {
        std::cout << "No recommendation: use at least 3 rounds.\n";
    } else if (std::none_of(eligible.begin(), eligible.end(), [](const Series* s) {
        return 2 * s->loaded_rounds > static_cast<int>(s->p95.size());
    })) {
        std::cout << "No recommendation: too few samples or overlapping requests.\n";
    } else {
        for (auto other : eligible) {
            if (other == &best) continue;
            int wins = 0;
            for (std::size_t i = 0; i < best.p95.size(); ++i)
                if (best.p95[i] < other->p95[i]) ++wins;
            if (2 * wins <= static_cast<int>(best.p95.size()) ||
                median(best.p95) >= 0.95 * median(other->p95)) {
                std::cout << "No clear winner: inconsistent rounds or P95 gap at most 5%.\n";
                return true;
            }
        }
        std::cout << "Recommended for this workload: " << best.name << " (median P95)\n";
    }
    return true;
}

}

bool optimize(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    auto series = select_strategies(options);
    const auto trials = series.size() * options.rounds;
    std::cout << options.image << " | " << options.replicas << " replicas | " << options.traffic.describe()
              << " per trial | "
              << options.rounds << " rounds | " << trials << " trials ("
              << trials * options.traffic.duration() << " s of traffic)" << std::endl;
    if (!options.weights.empty()) {
        std::cout << "Replica weights:";
        for (auto weight : options.weights) std::cout << ' ' << weight;
        std::cout << '\n';
    }
    std::deque<Container> containers;
    std::vector<std::string> ids;
    std::vector<HttpTarget> targets;
    for (int i = 0; i < options.replicas; ++i) {
        if (interrupted) return false;
        auto& replica = containers.emplace_back(options.image, options.port);
        ids.push_back(replica.id());
        targets.push_back({replica.url(options.port, "")});
    }

    std::cout << std::fixed << std::setprecision(3);
    for (int round = 0; round < options.rounds; ++round) {
        // Rotate the starting policy across rounds.
        for (std::size_t slot = 0; slot < series.size(); ++slot) {
            if (interrupted) return false;
            auto& s = series[(round + slot) % series.size()];
            auto strategy = make_strategy(s.strategy, 42 + round, options.weights);
            if (options.traffic.endpoints.size() > 1)
                std::cout << "[" << round + 1 << "] " << s.name << " paths\n";
            const auto trial = run_trial(targets, options, ids, *strategy, interrupted);
            if (interrupted) return false;
            s.record(trial);
            const auto& r = trial.result;
            std::cout << "[" << round + 1 << "] " << s.name << " | " << r.throughput
                      << " RPS | avg " << r.average << " ms | P95 " << r.p95
                      << " ms | P99 " << r.p99 << " ms | failed " << r.failed
                      << " | unsent " << r.unsent << " | per replica:";
            for (int count : trial.requests) std::cout << ' ' << count;
            std::cout << std::endl;
        }
    }
    for (auto& replica : containers) replica.remove();
    return summarize(series);
}

}
