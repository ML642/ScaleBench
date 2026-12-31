#pragma once

#include <algorithm>
#include <map>
#include <string>

namespace scalebench {

struct ResourceUsage {
    unsigned samples = 0;
    double cpu = 0, peak_cpu = 0;
    double memory = 0, peak_memory = 0; // MiB

    void record(double percent, double mib) {
        ++samples;
        cpu += (percent - cpu) / samples;
        memory += (mib - memory) / samples;
        peak_cpu = std::max(peak_cpu, percent);
        peak_memory = std::max(peak_memory, mib);
    }
};

using Resources = std::map<std::string, ResourceUsage>;

}
