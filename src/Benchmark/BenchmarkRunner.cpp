#include "BenchmarkRunner.hpp"
#include "Capacity.hpp"
#include <iomanip>
#include "Docker/Compose.hpp"
#include "Docker/Monitor.hpp"
#include "Docker/Container.hpp"
#include "Http/HttpClient.hpp"
#include "Metrics/BenchmarkReport.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <deque>
#include <stdexcept>

namespace scalebench {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

Trial run_trial(const std::vector<HttpTarget>& targets, const Options& opts,
                const std::vector<std::string>& containers, ILoadBalancingStrategy& strategy, const volatile std::sig_atomic_t& interrupted) {
    const auto& traffic = opts.traffic;
    const auto plan = schedule(traffic);
    const int planned = static_cast<int>(plan.size());
    const int pool_size = std::min(opts.concurrency, planned);
    HttpClient client(targets, traffic, pool_size);
    if (opts.mode != Mode::Capacity)
        std::cout << "HTTP pool: " << pool_size << " slots (limit " << opts.concurrency << ")\n";
    const bool routed = !opts.services.empty();
    std::vector<std::vector<std::size_t>> replicas(opts.services.size());
    std::vector<std::size_t> cursor(opts.services.size());
    for (std::size_t i = 0; i < targets.size() && !interrupted; ++i) {
        if (routed) {
            const auto index = targets[i].service;
            const auto& service = opts.services.at(index);
            replicas[index].push_back(i);
            client.wait_ready(i, service.readiness, service.name, interrupted, opts.readiness_timeout);
        } else {
            client.wait_ready(i, traffic.readiness, "replica " + std::to_string(i), interrupted, opts.readiness_timeout);
        }
    }
    if (interrupted) return {};
    for (std::size_t i = 0; i < replicas.size(); ++i)
        if (replicas[i].empty()) throw std::runtime_error("No HTTP target for " + opts.services[i].name);
    std::vector<unsigned> active(targets.size());
    std::vector<int> counts(targets.size());
    int overlapping = 0;
    BenchmarkReport report(planned);
    std::vector<BenchmarkReport> breakdown;
    std::vector<BenchmarkReport> service_reports;
    std::vector<std::vector<BenchmarkReport>> stage_reports;
    if (routed || opts.mode == Mode::Compare) {
        std::vector<int> planned_by_service(opts.services.size());
        std::vector<std::vector<int>> by_stage;
        if ((opts.mode == Mode::Compare || opts.discover_http) && traffic.stages.size() > 1)
            by_stage.resize(traffic.stages.size(), std::vector<int>(opts.services.size() + 1));
        for (const auto& request : plan) {
            const auto service = traffic.endpoints[request.endpoint].service;
            if (routed) ++planned_by_service[service];
            if (!by_stage.empty()) {
                ++by_stage[request.stage][0];
                if (routed) ++by_stage[request.stage][service + 1];
            }
        }
        for (int count : planned_by_service) service_reports.emplace_back(count);
        for (const auto& stage : by_stage) {
            auto& reports = stage_reports.emplace_back();
            for (int count : stage) reports.emplace_back(count);
        }
    }
    if (routed || traffic.endpoints.size() > 1) {
        std::vector<int> per_path(traffic.endpoints.size());
        for (const auto& request : plan) ++per_path[request.endpoint];
        for (int count : per_path) breakdown.emplace_back(count);
    }

    Monitor monitor(opts.monitor, containers);
    const auto start = Clock::now();
    const auto finish = start + std::chrono::seconds(traffic.duration());
    std::size_t next = 0;
    bool blocked = false;

    while (!interrupted) {
        // Drain completions before choosing a replica, including failed transfers.
        client.perform();
        while (auto result = client.next_result()) {
            --active[result->replica];
            if (!stage_reports.empty())
                stage_reports[result->stage][0].record(result->milliseconds, result->success);
            if (routed) {
                const auto service = targets[result->replica].service;
                service_reports[service].record(result->milliseconds, result->success);
                if (!stage_reports.empty())
                    stage_reports[result->stage][service + 1].record(result->milliseconds, result->success);
            } else if (result->success) strategy.observe(result->replica, result->milliseconds);
            report.record(result->milliseconds, result->success);
            if (!breakdown.empty())
                breakdown[result->endpoint].record(result->milliseconds, result->success);
        }

        auto now = Clock::now();
        // Missed starts stay unsent. Never replay a backlog in the next stage.
        while (next < plan.size() && now >= start + plan[next].deadline) ++next;
        const auto due = next < plan.size() ? start + plan[next].offset : finish;
        if (next < plan.size() && client.available() && now >= due) {
            if (client.busy()) ++overlapping;
            // Select a service by endpoint weight, then rotate its replicas independently.
            const auto service = traffic.endpoints[plan[next].endpoint].service;
            const auto replica = routed ? replicas[service][cursor[service]++ % replicas[service].size()]
                                        : strategy.select(active);
            client.send(replica, plan[next]);
            ++active[replica];
            ++counts[replica];
            ++next;
            continue;
        }
        if (now >= finish && !client.busy()) break;

        // Keep polling after the deadline until in-flight requests finish.
        auto timeout = 50ms;
        if (client.available() && now < finish) {
            timeout = std::clamp(std::chrono::ceil<std::chrono::milliseconds>(due - now), 0ms, 50ms);
        }
        const bool full = !client.available() && next < plan.size();
        client.poll(timeout);
        if (full && Clock::now() >= due) blocked = true;
    }

    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    Trial trial{report.finish(elapsed), std::move(counts), overlapping, {}, {}, monitor.finish(), {}, blocked};
    if (opts.mode == Mode::Capacity) return trial;
    if (!interrupted) {
        for (std::size_t i = 0; i < stage_reports.size(); ++i) {
            auto& results = trial.stages.emplace_back();
            for (auto& service : stage_reports[i])
                results.push_back(service.finish(traffic.stages[i].seconds));
            if (opts.mode == Mode::Run && traffic.stages[i].rps) {
                std::cout << "Stage " << i + 1 << " | " << traffic.stages[i].rps << " RPS | ";
                results.front().print();
            }
        }
        for (std::size_t i = 0; i < service_reports.size(); ++i) {
            auto stats = service_reports[i].finish(elapsed);
            trial.services.push_back(stats);
            std::cout << "Service " << opts.services[i].name << " | completed " << stats.completed
                      << " | failed " << stats.failed << " | unsent " << stats.unsent
                      << " | " << stats.throughput << " RPS";
            if (stats.completed) std::cout << " | P95 " << stats.p95 << " ms | P99 " << stats.p99
                                           << " ms | avg " << stats.average << " ms";
            std::cout << '\n';
        }
        for (std::size_t i = 0; i < breakdown.size(); ++i) {
            const auto stats = breakdown[i].finish(elapsed);
            if (opts.discover_http) trial.endpoints.push_back(stats);
            const auto& endpoint = traffic.endpoints[i];
            if (routed) std::cout << "  [" << opts.services[endpoint.service].name << "]";
            std::cout << "  " << endpoint.method << ' ' << endpoint.path << " | completed " << stats.completed
                      << " | failed " << stats.failed << " | unsent " << stats.unsent;
            if (stats.completed) std::cout << " | P95 " << stats.p95 << " ms";
            std::cout << '\n';
        }
    }
    return trial;
}

template<class Result>
static Result with_targets(const Options& options, const volatile std::sig_atomic_t& interrupted, auto measure) {
    if (options.uses_compose()) {
        auto run = options;
        ComposeProject project(run.find_compose ? find_compose_file(".") : run.compose_file);
        auto targets = project.start(run, interrupted);
        if (interrupted) return {};
        auto result = measure(targets, run, project.containers());
        project.stop();
        return result;
    }
    if (!options.services.empty()) {
        Network network;
        std::deque<Container> containers;
        std::vector<std::string> ids;
        std::vector<HttpTarget> targets;
        for (const auto& service : options.services) {
            if (interrupted) return {};
            auto& container = containers.emplace_back(service.image, service.port, &network, service.name);
            ids.push_back(container.id());
            targets.push_back({container.url(service.port, ""), targets.size()});
            std::cout << service.name << " | " << service.image << " | " << targets.back().origin << '\n';
        }
        auto result = measure(targets, options, ids);
        for (auto& container : containers) container.remove();
        return result;
    }

    Container container(options.image, options.port);
    auto url = container.url(options.port, "");
    const auto& endpoints = options.traffic.endpoints;
    if (endpoints.size() == 1)
        std::cout << endpoints.front().method << ' ' << url << endpoints.front().path;
    else
        std::cout << url << " | " << endpoints.size() << " endpoints";
    std::cout << " | ";
    auto result = measure({{url}}, options, {container.id()});
    container.remove();
    return result;
}

Trial run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    return with_targets<Trial>(options, interrupted, [&](const std::vector<HttpTarget>& targets,
            const Options& run, const std::vector<std::string>& ids) {
        if (!run.services.empty()) std::cout << "Combined load | ";
        std::cout << run.traffic.describe() << std::endl;
        auto strategy = make_strategy(Strategy::RoundRobin);
        return run_trial(targets, run, ids, *strategy, interrupted);
    });
}

bool run_capacity(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    return with_targets<bool>(options, interrupted, [&](const std::vector<HttpTarget>& targets,
            Options run, const std::vector<std::string>& ids) {
        const auto& limits = run.capacity;
        std::cout << "Capacity | " << limits.seconds << " s per trial | concurrency " << run.concurrency
                  << " | P95 <= " << limits.p95_ms << " ms | errors <= " << limits.max_error_percent
                  << "% | successful RPS >= 99% of target" << std::endl;
        Monitor monitor(run.monitor, ids);
        run.monitor = false;
        auto range = search_capacity(limits, [&](int rate, int attempt) -> CapacitySample {
            if (interrupted) return {0, 0, Verdict::Interrupted};
            run.traffic.stages = {{rate, limits.seconds}};
            auto strategy = make_strategy(Strategy::RoundRobin);
            auto trial = run_trial(targets, run, ids, *strategy, interrupted);
            if (interrupted) return {0, 0, Verdict::Interrupted};
            const auto& r = trial.result;
            auto sample = assess_capacity(limits, rate, r, trial.pool_blocked);
            std::cout << std::fixed << std::setprecision(2) << "Target " << rate
                      << " RPS | trial " << attempt << "/2 | successful " << sample.successful_rps
                      << " RPS | P95 " << r.p95
                      << " ms | errors " << sample.errors << "% | unsent " << r.unsent
                      << " | " << label(sample.verdict) << std::endl;
            return sample;
        });
        monitor.finish();
        if (interrupted) return false;
        if (!range.confirmed) std::cout << "No sustainable rate confirmed.\n";
        else {
            std::cout << "Sustainable target: ";
            if (!range.rejected || range.reason == Verdict::Pool) std::cout << "at least ";
            std::cout << range.confirmed << " RPS | lower of two successful rates: "
                      << range.goodput << " RPS\n";
        }
        if (!range.rejected) std::cout << "Reached --max-rps. Upper bound unknown.\n";
        else std::cout << "Lowest rejected target: " << range.rejected << " RPS | " << label(range.reason) << '\n';
        if (range.reason == Verdict::Pool)
            std::cout << "Generator ran out of slots. Increase --concurrency to check the application limit.\n";
        return range.confirmed > 0;
    });
}

}
