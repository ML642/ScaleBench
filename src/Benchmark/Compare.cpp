#include "Compare.hpp"
#include "BenchmarkRunner.hpp"
#include "Docker/Image.hpp"
#include "Git/Repository.hpp"

#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace scalebench {
namespace {

void print_comparison(const std::string& base, const BenchmarkResult& a,
                      const std::string& candidate, const BenchmarkResult& b) {
    std::cout << std::fixed << std::setprecision(2)
              << std::left << std::setw(16) << "Metric" << std::right
              << std::setw(14) << base.substr(0, 12) << std::setw(14) << candidate.substr(0, 12)
              << std::setw(14) << "Delta" << '\n';
    auto row = [](const char* label, auto before, auto after) {
        std::cout << std::left << std::setw(16) << label << std::right
                  << std::setw(14) << before << std::setw(14) << after
                  << std::showpos << std::setw(14) << after - before << std::noshowpos << '\n';
    };
    row("Completed", a.completed, b.completed);
    row("Failed", a.failed, b.failed);
    row("Unsent", a.unsent, b.unsent);
    row("Throughput RPS", a.throughput, b.throughput);
    row("Average ms", a.average, b.average);
    row("P95 ms", a.p95, b.p95);
    row("P99 ms", a.p99, b.p99);
}
}

bool compare(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    const Repository repo(options.repo);
    const auto base = repo.resolve(options.baseline);
    const auto candidate = repo.resolve(options.candidate);
    if (base == candidate)
        throw std::invalid_argument("Both refs resolve to " + base.substr(0, 12) +
                                    ". Choose two different commits, e.g. HEAD~1 HEAD");

    std::cout << "Baseline  " << options.baseline << " " << base.substr(0, 12)
              << "\nCandidate " << options.candidate << " " << candidate.substr(0, 12) << std::endl;
    Image first(*repo.archive(base));
    if (interrupted) return false;
    Image second(*repo.archive(candidate));
    if (interrupted) return false;

    auto run = options;
    run.image = first.tag();
    std::cout << "Baseline " << base.substr(0, 12) << " | ";
    auto a = run_benchmark(run, interrupted);
    if (interrupted) return false;
    run.image = second.tag();
    std::cout << "Candidate " << candidate.substr(0, 12) << " | ";
    auto b = run_benchmark(run, interrupted);
    if (interrupted) return false;

    print_comparison(base, a, candidate, b);
    return a.success() && b.success();
}

}
