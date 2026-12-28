#include "BenchmarkReport.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <numeric>

namespace scalebench {

BenchmarkReport::BenchmarkReport(int planned) : planned_(planned) {
    latency_.reserve(planned);
}

void BenchmarkReport::record(double milliseconds, bool success) {
    latency_.push_back(milliseconds);
    if (!success) ++failed_;
}

BenchmarkResult BenchmarkReport::finish(double elapsed_seconds) {
    if (latency_.empty()) return {0, 0, planned_, 0, 0, 0, 0};
    const int completed = static_cast<int>(latency_.size());
    const auto unsent = planned_ - completed;
    std::sort(latency_.begin(), latency_.end());
    auto percentile = [&](int p) { return latency_[(completed * p - 1) / 100]; };
    const double average = std::accumulate(latency_.begin(), latency_.end(), 0.0) / completed;

    return {completed, failed_, unsent, completed / elapsed_seconds, average, percentile(95), percentile(99)};
}

void BenchmarkResult::print() const {
    std::cout << std::fixed << std::setprecision(2)
              << "Completed: " << completed << "  Successful: " << completed - failed
              << "  Failed: " << failed << "  Unsent: " << unsent
              << "\nThroughput: " << throughput << " RPS"
              << "\nAverage: " << average << " ms  P95: " << p95
              << " ms  P99: " << p99 << " ms\n";
}

}
