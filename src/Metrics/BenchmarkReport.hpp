#pragma once

#include <vector>

namespace scalebench {

class BenchmarkReport {
public:
    explicit BenchmarkReport(int planned);
    void record(double milliseconds, bool success);
    bool print(double elapsed_seconds);

private:
    int planned_;
    int failed_ = 0;
    std::vector<double> latency_;
};

}
