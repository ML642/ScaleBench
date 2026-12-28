#pragma once

#include "Config/Options.hpp"
#include "Metrics/BenchmarkReport.hpp"
#include <csignal>

namespace scalebench {
BenchmarkResult run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted);
}
