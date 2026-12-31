#pragma once

#include "Config/Options.hpp"
#include "Http/Target.hpp"
#include "Metrics/BenchmarkReport.hpp"
#include "Metrics/Resources.hpp"
#include "LoadBalancer/Strategy.hpp"
#include <csignal>
#include <vector>

namespace scalebench {

struct Trial {
    BenchmarkResult result;
    std::vector<int> requests;
    int overlapping = 0;
    std::vector<BenchmarkResult> services;
    // Column 0 is the whole workload, followed by services in scenario order.
    std::vector<std::vector<BenchmarkResult>> stages;
    Resources resources;
    std::vector<BenchmarkResult> endpoints;
    bool pool_blocked = false;
};

Trial run_trial(const std::vector<HttpTarget>& targets, const Options& options,
                const std::vector<std::string>& containers, ILoadBalancingStrategy& strategy, const volatile std::sig_atomic_t& interrupted);

bool run_capacity(const Options& options, const volatile std::sig_atomic_t& interrupted);
Trial run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted);
}
