#pragma once

#include "Config/Options.hpp"
#include "Metrics/BenchmarkReport.hpp"
#include "LoadBalancer/Strategy.hpp"
#include <csignal>
#include <vector>

namespace scalebench {
struct Trial {
    BenchmarkResult result;
    std::vector<int> requests;
    int overlapping = 0;
};

Trial run_trial(const std::vector<std::string>& urls, const Options& options,
                ILoadBalancingStrategy& strategy, const volatile std::sig_atomic_t& interrupted);

BenchmarkResult run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted);
}
