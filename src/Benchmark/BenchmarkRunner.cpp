#include "BenchmarkRunner.hpp"
#include "Docker/Container.hpp"
#include "Http/HttpClient.hpp"
#include "Metrics/BenchmarkReport.hpp"

#include <algorithm>
#include <chrono>
#include <iostream>

namespace scalebench {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

BenchmarkResult execute(HttpClient& client, const Options& opts, const volatile std::sig_atomic_t& interrupted) {
    BenchmarkReport report(opts.rps * opts.seconds);
    const auto start = Clock::now();
    const auto finish = start + std::chrono::seconds(opts.seconds);
    int sent = 0;

    // Schedule relative to the start so rounding errors do not accumulate.
    auto next_send = [&] {
        return start + std::chrono::nanoseconds(sent * 1000000000LL / opts.rps);
    };

    while (!interrupted) {
        auto now = Clock::now();
        if (now < finish && client.available() && now >= next_send()) {
            client.send();
            ++sent;
        }

        client.perform();
        while (auto result = client.next_result()) {
            report.record(result->milliseconds, result->success);
        }

        now = Clock::now();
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
    return report.finish(elapsed);
}
}

BenchmarkResult run_benchmark(const Options& options, const volatile std::sig_atomic_t& interrupted) {
    Container container(options.image, options.port);
    auto url = container.url(options.port, options.path);
    std::cout << "GET " << url << " | " << options.rps << " RPS for "
              << options.seconds << " s" << std::endl;

    HttpClient client(url, std::min(32, options.rps * options.seconds));
    client.wait_ready(interrupted);
    auto result = execute(client, options, interrupted);
    container.remove();
    return result;
}

}
