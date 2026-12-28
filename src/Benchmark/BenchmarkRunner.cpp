#include "BenchmarkRunner.hpp"
#include "Docker/Container.hpp"
#include "Http/HttpClient.hpp"
#include "Metrics/BenchmarkReport.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>

namespace scalebench {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

Trial run_trial(const std::vector<std::string>& urls, const Options& opts,
                ILoadBalancingStrategy& strategy, const volatile std::sig_atomic_t& interrupted) {
    HttpClient client(urls, std::min(32, opts.rps * opts.seconds));
    client.wait_ready(interrupted);
    std::vector<unsigned> active(urls.size());
    std::vector<int> counts(urls.size());
    int overlapping = 0;
    BenchmarkReport report(opts.rps * opts.seconds);
    const auto start = Clock::now();
    const auto finish = start + std::chrono::seconds(opts.seconds);
    int sent = 0;

    // Schedule relative to the start so rounding errors do not accumulate.
    auto next_send = [&] {
        return start + std::chrono::nanoseconds(sent * 1000000000LL / opts.rps);
    };

    while (!interrupted) {
        // Drain completions before choosing a replica, including failed transfers.
        client.perform();
        while (auto result = client.next_result()) {
            --active[result->replica];
            // Fast errors should never make a failing replica look attractive.
            if (result->success) strategy.observe(result->replica, result->milliseconds);
            report.record(result->milliseconds, result->success);
        }

        auto now = Clock::now();
        if (now < finish && client.available() && now >= next_send()) {
            if (client.busy()) ++overlapping;
            const auto replica = strategy.select(active);
            client.send(replica);
            ++active[replica];
            ++counts[replica];
            ++sent;
            continue;
        }
        if (now >= finish && !client.busy()) break;

        // Keep polling after the deadline until in-flight requests finish.
        auto timeout = 50ms;
        if (client.available() && now < finish) {
            auto wake = std::min(finish, next_send());
            timeout = std::clamp(std::chrono::ceil<std::chrono::milliseconds>(wake - now), 0ms, 50ms);
        }
        client.poll(timeout);
    }

    const double elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    return {report.finish(elapsed), std::move(counts), overlapping};
}

BenchmarkResult run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    Container container(options.image, options.port);
    auto url = container.url(options.port, options.path);
    std::cout << "GET " << url << " | " << options.rps << " RPS for "
              << options.seconds << " s" << std::endl;

    auto strategy = make_strategy(Strategy::RoundRobin);
    auto result = run_trial({url}, options, *strategy, interrupted).result;
    container.remove();
    return result;
}

}
