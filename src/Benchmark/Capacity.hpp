#pragma once

#include "Config/Options.hpp"
#include "Metrics/BenchmarkReport.hpp"
#include <algorithm>
#include <string_view>

namespace scalebench {

enum class Verdict { Pass, Interrupted, Empty, ErrorRate, Latency, Pool, Goodput };

inline std::string_view label(Verdict verdict) {
    switch (verdict) {
        case Verdict::Pass: return "PASS";
        case Verdict::Interrupted: return "INTERRUPTED";
        case Verdict::Empty: return "NO COMPLETIONS";
        case Verdict::ErrorRate: return "ERROR RATE";
        case Verdict::Latency: return "P95";
        case Verdict::Pool: return "POOL SATURATED";
        case Verdict::Goodput: return "LOW GOODPUT";
    }
    return "UNKNOWN";
}

struct CapacitySample {
    double successful_rps;
    double errors;
    Verdict verdict;
};

inline CapacitySample assess_capacity(const CapacitySettings& limits, int rate,
                                      const BenchmarkResult& result, bool pool_blocked) {
    if (!result.completed) return {0, 0, Verdict::Empty};
    const double errors = 100.0 * result.failed / result.completed;
    const double goodput = result.throughput * (result.completed - result.failed) / result.completed;
    Verdict verdict = Verdict::Pass;
    if (errors > limits.max_error_percent) verdict = Verdict::ErrorRate;
    else if (result.p95 > limits.p95_ms) verdict = Verdict::Latency;
    else if (goodput < rate * 0.99)
        verdict = pool_blocked && result.unsent ? Verdict::Pool : Verdict::Goodput;
    return {goodput, errors, verdict};
}

struct CapacityRange {
    int confirmed = 0;
    int rejected = 0;
    double goodput = 0;
    Verdict reason = Verdict::Pass;
};

// A failed confirmation rejects the rate. Keep searching below it, even
// below the initial probe, until a positive rate passes or 1 RPS fails.
inline CapacityRange search_capacity(const CapacitySettings& limits, auto measure) {
    CapacityRange range;
    int rate = std::min(limits.start, limits.maximum);
    while (true) {
        auto first = measure(rate, 1);
        if (first.verdict == Verdict::Interrupted) return {};
        auto second = first.verdict == Verdict::Pass ? measure(rate, 2) : first;
        if (second.verdict == Verdict::Interrupted) return {};
        if (second.verdict == Verdict::Pass) {
            range.confirmed = rate;
            range.goodput = std::min(first.successful_rps, second.successful_rps);
            if (rate == limits.maximum) return range;
        } else {
            range.rejected = rate;
            range.reason = second.verdict;
        }
        if (!range.rejected) rate = std::min(2 * rate, limits.maximum);
        else {
            int gap = range.rejected - range.confirmed;
            if (gap <= (range.confirmed ? limits.precision : 1)) return range;
            rate = range.confirmed + gap / 2;
        }
    }
}

}
