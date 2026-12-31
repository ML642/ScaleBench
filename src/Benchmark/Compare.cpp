#include "Compare.hpp"
#include "BenchmarkRunner.hpp"
#include "Docker/Compose.hpp"
#include "Docker/Image.hpp"
#include "Git/Repository.hpp"
#include "Metrics/ComparisonReport.hpp"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace scalebench {
namespace {

void print_comparison(const std::string& base, const BenchmarkResult& a,
                      const std::string& candidate, const BenchmarkResult& b) {
    std::cout << std::fixed << std::setprecision(2)
              << std::left << std::setw(16) << "Metric" << std::right
              << std::setw(14) << base.substr(0, 12) << std::setw(14) << candidate.substr(0, 12)
              << std::setw(14) << "Delta" << std::setw(12) << "Change" << '\n';
    auto row = [&](const char* label, auto before, auto after, bool latency = false) {
        const bool valid = !latency || (a.completed && b.completed);
        std::cout << std::left << std::setw(16) << label << std::right
                  << std::setw(14);
        if (latency && !a.completed) std::cout << "n/a";
        else std::cout << before;
        std::cout << std::setw(14);
        if (latency && !b.completed) std::cout << "n/a";
        else std::cout << after;
        std::cout << std::showpos << std::setw(14);
        if (valid) std::cout << after - before;
        else std::cout << "n/a";
        if (valid && before) std::cout << std::setw(11) << 100.0 * (after - before) / before << '%';
        else std::cout << std::setw(12) << "n/a";
        std::cout << std::noshowpos << '\n';
    };
    row("Completed", a.completed, b.completed);
    row("Failed", a.failed, b.failed);
    row("Unsent", a.unsent, b.unsent);
    row("Throughput RPS", a.throughput, b.throughput);
    row("Average ms", a.average, b.average, true);
    row("P95 ms", a.p95, b.p95, true);
    row("P99 ms", a.p99, b.p99, true);
}

Trial run_revision(const Repository& repo, const std::string& commit, Options& options,
                   const volatile std::sig_atomic_t& interrupted) {
    Snapshot snapshot;
    snapshot.extract(*repo.archive(commit));
    if (interrupted) return {};
    const bool fixed = !options.compose_service.empty();
    if (fixed) snapshot.file("Dockerfile");
    const auto file = options.find_compose ? find_compose_file(fixed ? "." : snapshot.root()) : options.compose_file;
    ComposeProject project(fixed ? file : snapshot.file(file));
    auto targets = project.start(options, interrupted, {snapshot.root(), options.compose_service});
    if (interrupted) return {};
    auto strategy = make_strategy(Strategy::RoundRobin);
    std::cout << "Combined load | " << options.traffic.describe() << std::endl;
    auto trial = run_trial(targets, options, project.containers(), *strategy, interrupted);
    project.stop();
    return trial;
}

ComparisonSeries summarize(const std::vector<Trial>& trials, auto select) {
    ComparisonSeries series;
    auto& total = series.summary;
    for (const auto& trial : trials) {
        const auto& r = series.rounds.emplace_back(select(trial));
        total.completed += r.completed;
        total.failed += r.failed;
        total.unsent += r.unsent;
    }
    auto median = [&](double BenchmarkResult::*field) {
        std::vector<double> samples;
        for (const auto& r : series.rounds) {
            if (r.completed || field == &BenchmarkResult::throughput) samples.push_back(r.*field);
        }
        if (samples.empty()) return 0.0;
        std::sort(samples.begin(), samples.end());
        return (samples[(samples.size() - 1) / 2] + samples[samples.size() / 2]) / 2;
    };
    total.throughput = median(&BenchmarkResult::throughput);
    total.average = median(&BenchmarkResult::average);
    total.p95 = median(&BenchmarkResult::p95);
    total.p99 = median(&BenchmarkResult::p99);
    return series;
}

bool report_results(const Options& options, const std::string& base, const std::string& candidate,
                    const std::vector<Trial>& before, const std::vector<Trial>& after) {
    std::vector<ComparisonRow> rows;
    auto add = [&](const std::string& service, int stage, auto select) {
        rows.push_back({service, stage, summarize(before, select), summarize(after, select)});
        const auto& row = rows.back();
        print_comparison(base, row.baseline.summary, candidate, row.candidate.summary);
    };
    if (options.uses_compose())
        std::cout << "\nCompose comparison | Candidate - Baseline | " << options.rounds
                  << " round(s) | summed counts, median rates and latencies\n\nOverall\n";
    for (std::size_t column = 0; column <= options.services.size(); ++column) {
        const std::string service = column ? options.services[column - 1].name : "";
        if (column) std::cout << "\nService " << service << " | comparison\n";
        add(service, 0, [column](const Trial& t) { return column ? t.services.at(column - 1) : t.result; });
        for (std::size_t stage = 0; stage < before.front().stages.size(); ++stage) {
            const auto load = options.traffic.stages[stage];
            if (!load.rps) continue;
            std::cout << "\nStage " << stage + 1 << " | " << (column ? service : "Overall")
                      << " | " << load.rps << " RPS combined for " << load.seconds << " s\n";
            add(service, static_cast<int>(stage + 1), [=](const Trial& t) { return t.stages.at(stage).at(column); });
        }
    }
    const auto& overall = rows.front();
    ComparisonDetails details;
    details.checks = check_regressions(options, overall.baseline.summary, overall.candidate.summary);
    bool passed = true;
    for (const auto& check : details.checks) {
        std::cout << "Overall " << check.metric << " regression | limit " << check.limit << "% | ";
        if (!check.change) std::cout << "INCONCLUSIVE (incomplete trial or zero baseline)";
        else std::cout << *check.change << "% | " << (check.passed() ? "PASS" : "FAIL");
        std::cout << '\n';
        if (!check.passed()) passed = false;
    }
    if (!options.report.empty()) {
        if (options.monitor) {
            for (const auto& trial : before) details.baseline.push_back(trial.resources);
            for (const auto& trial : after) details.candidate.push_back(trial.resources);
        }
        for (std::size_t i = 0; i < options.route_templates.size(); ++i) {
            const auto& service = options.services.at(options.traffic.endpoints[i].service);
            auto select = [i](const Trial& trial) { return trial.endpoints.at(i); };
            details.routes.push_back({service.name, 0, summarize(before, select), summarize(after, select)});
        }
        write_comparison_report(options, base, candidate, rows, details);
    }
    std::cout << "\nOverall comparison for README (Markdown)\n\n"
              << "| Commit | Throughput (RPS) | P95 (ms) | Failed | Unsent |\n"
              << "| --- | ---: | ---: | ---: | ---: |\n";
    auto print_revision = [](const std::string& commit, const BenchmarkResult& result) {
        std::cout << "| `" << commit.substr(0, 12) << "` | " << std::fixed
                  << std::setprecision(2) << result.throughput << " | ";
        if (result.completed) std::cout << result.p95;
        else std::cout << "n/a";
        std::cout << " | " << result.failed << " | " << result.unsent << " |\n";
    };
    print_revision(base, overall.baseline.summary);
    print_revision(candidate, overall.candidate.summary);
    return passed;
}

bool compare_projects(const Repository& repo, const std::string& base, const std::string& candidate,
                      Options options, const volatile std::sig_atomic_t& interrupted) {
    std::vector<Trial> before, after;
    bool success = true;
    for (int round = 0; round < options.rounds; ++round) {
        for (int slot = 0; slot < 2; ++slot) {
            if (interrupted) return false;
            const bool first = (round + slot) % 2 == 0;
            const auto& commit = first ? base : candidate;
            std::cout << "\nRound " << round + 1 << '/' << options.rounds
                      << (first ? " | Baseline " : " | Candidate ") << commit.substr(0, 12) << std::endl;
            auto trial = run_revision(repo, commit, options, interrupted);
            if (interrupted) return false;
            success = success && trial.result.success();
            (first ? before : after).push_back(std::move(trial));
        }
    }
    return report_results(options, base, candidate, before, after) && success;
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
    if (options.uses_compose())
        return compare_projects(repo, base, candidate, options, interrupted);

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

    return report_results(options, base, candidate, {a}, {b}) && a.result.success() && b.result.success();
}

}
