#include "Monitor.hpp"
#include "System/Command.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace scalebench {
namespace {

double memory_mib(double value, const std::string& unit) {
    if (unit == "B") return value / (1024 * 1024);
    if (unit == "KiB") return value / 1024;
    if (unit == "MiB") return value;
    if (unit == "GiB") return value * 1024;
    if (unit == "TiB") return value * 1024 * 1024;
    throw std::runtime_error("Unknown Docker memory unit");
}

void record(Resources& usage, const std::string& line) {
    std::istringstream input(line);
    std::string name, unit;
    double cpu, memory;
    char percent;
    if (!(input >> name >> cpu >> percent >> memory >> unit) || percent != '%' ||
        !std::isfinite(cpu) || !std::isfinite(memory) || cpu < 0 || memory < 0)
        throw std::runtime_error("Invalid docker stats sample");
    const double mib = memory_mib(memory, unit);
    usage[name].record(cpu, mib);
}

}

Monitor::Monitor(bool enabled, const std::vector<std::string>& containers) {
    if (!enabled) return;
    if (containers.empty()) throw std::invalid_argument("No containers to monitor");
    std::vector<std::string> command{"timeout", "-k", "1", "6", "docker", "stats",
        "--no-stream", "--format", "{{.Name}}\t{{.CPUPerc}}\t{{.MemUsage}}", "--"};
    command.insert(command.end(), containers.begin(), containers.end());
    worker_ = std::jthread([this, command, expected = containers.size()](std::stop_token stop) {
        try {
            while (!stop.stop_requested()) {
                // A Docker snapshot takes about one second. Discard late samples during teardown.
                std::istringstream output(command_text(command));
                if (stop.stop_requested()) break;
                std::size_t count = 0;
                for (std::string line; std::getline(output, line); ) {
                    if (line.empty()) continue;
                    record(usage_, line);
                    ++count;
                }
                if (count != expected) throw std::runtime_error("Incomplete docker stats snapshot");
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        } catch (const std::exception& e) {
            warning_ = e.what();
        }
    });
}

Resources Monitor::finish() {
    if (!worker_.joinable()) return {};
    worker_.request_stop();
    worker_.join();
    if (!warning_.empty()) std::cerr << "Monitoring warning: " << warning_ << '\n';
    if (usage_.empty()) std::cerr << "Monitoring: no samples during load. Try a longer trial.\n";
    for (const auto& [name, r] : usage_) {
        std::ostringstream line;
        line << std::fixed << std::setprecision(2) << "Container " << name
             << " | CPU avg/peak " << r.cpu << "% / " << r.peak_cpu
             << "% | RAM avg/peak " << r.memory << " / " << r.peak_memory
             << " MiB | samples " << r.samples << '\n';
        std::cout << line.str();
    }
    return std::move(usage_);
}

}
