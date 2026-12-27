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

bool BenchmarkReport::print(double elapsed_seconds) {
    if (latency_.empty()) return false;
    const auto completed = latency_.size();
    const auto unsent = planned_ - completed;
    std::sort(latency_.begin(), latency_.end());
    auto percentile = [&](int p) { return latency_[(completed * p - 1) / 100]; };
    const double average = std::accumulate(latency_.begin(), latency_.end(), 0.0) / completed;

    std::cout << std::fixed << std::setprecision(2)
              << "Completed: " << completed << "  Successful: " << completed - failed_
              << "  Failed: " << failed_ << "  Unsent: " << unsent
              << "\nThroughput: " << completed / elapsed_seconds << " RPS"
              << "\nAverage: " << average << " ms  P95: " << percentile(95)
              << " ms  P99: " << percentile(99) << " ms\n";
    return failed_ == 0 && unsent == 0;
}

}
