#pragma once

#include "Config/Options.hpp"
#include <csignal>

namespace scalebench {
bool run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted);
}
