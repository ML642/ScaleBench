#pragma once

#include "BenchmarkReport.hpp"
#include "Config/Options.hpp"
#include <cmath>

namespace scalebench {

struct RegressionCheck {
    std::string metric;
    double limit;
    std::optional<double> change; // Positive means worse, including a throughput drop.

    bool passed() const { return change && *change <= limit; }
};

inline std::vector<RegressionCheck> check_regressions(const Options& options,
                                                      const BenchmarkResult& a, const BenchmarkResult& b) {
    std::vector<RegressionCheck> checks;
    auto check = [&](const char* metric, std::optional<double> limit, double base, double candidate, int sign) {
        if (!limit) return;
        RegressionCheck result{metric, *limit, std::nullopt};
        if (a.success() && b.success() && base > 0) {
            const double change = sign * (candidate - base) * 100.0 / base;
            if (std::isfinite(change)) result.change = change;
        }
        checks.push_back(result);
    };
    check("P95", options.p95_regression, a.p95, b.p95, 1);
    check("P99", options.p99_regression, a.p99, b.p99, 1);
    check("Throughput", options.throughput_regression, a.throughput, b.throughput, -1);
    return checks;
}

}
