#pragma once

#include "BenchmarkReport.hpp"
#include "Regression.hpp"
#include "Resources.hpp"
#include "Config/Options.hpp"

#include <string>
#include <vector>

namespace scalebench {

struct ComparisonSeries {
    BenchmarkResult summary{};
    std::vector<BenchmarkResult> rounds;
};

struct ComparisonRow {
    std::string service; // Empty for the whole stack.
    int stage; // Zero for the complete run, otherwise one-based.
    ComparisonSeries baseline;
    ComparisonSeries candidate;
};

struct ComparisonDetails {
    std::vector<RegressionCheck> checks;
    std::vector<ComparisonRow> routes;
    std::vector<Resources> baseline, candidate;
};

void write_comparison_report(const Options& options, const std::string& baseline,
                             const std::string& candidate, const std::vector<ComparisonRow>& rows,
                             const ComparisonDetails& details);

}
