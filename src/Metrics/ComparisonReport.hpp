#pragma once

#include "BenchmarkReport.hpp"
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

void write_comparison_report(const Options& options, const std::string& baseline,
                             const std::string& candidate, const std::vector<ComparisonRow>& rows);

}
