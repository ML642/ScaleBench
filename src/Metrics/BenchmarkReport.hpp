#pragma once

#include <vector>

namespace scalebench {

struct BenchmarkResult {
    int completed, failed, unsent;
    double throughput, average, p95, p99;

    bool success() const { return completed > 0 && failed == 0 && unsent == 0; }
    void print() const;
};

class BenchmarkReport {
public:
    explicit BenchmarkReport(int planned);
    void record(double milliseconds, bool success);
    BenchmarkResult finish(double elapsed_seconds);

private:
    int planned_;
    int failed_ = 0;
    std::vector<double> latency_;
};

}
