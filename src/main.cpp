#include "Benchmark/BenchmarkRunner.hpp"
#include "Benchmark/Compare.hpp"
#include "Benchmark/Optimize.hpp"
#include "Simulation/SimulationRunner.hpp"
#include "Config/ArgumentParser.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string_view>

namespace {
volatile std::sig_atomic_t interrupted = 0;
#ifdef SCALEBENCH_HTTP
void interrupt(int) { interrupted = 1; }
#endif
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "scalebench simulate\n"
                     "scalebench import nginx FILE [--port 80] [--readiness-path /ready] [--include-writes] > traffic.json\n";
#ifdef SCALEBENCH_HTTP
        std::cout << "scalebench run (--image IMAGE | --config FILE) [options]\n"
                     "scalebench run [--compose [FILE]] [--config FILE] [options]\n"
                     "  From an app folder, run finds public GET routes and monitors containers.\n"
                     "  Automatic Compose load: 10, 50, 100, 200 RPS for 5 seconds each.\n"
                     "scalebench capacity [--compose [FILE] | --image IMAGE] [--config FILE]\n"
                     "  Estimate the highest sustainable RPS. Each rate must pass two trials.\n"
                     "  --start-rps 50 --max-rps 1000 --precision 10 --duration 5\n"
                     "  --p95-ms 200 --max-error-rate 1 (percent) --concurrency 128\n"
                     "scalebench compare BASE CANDIDATE [--repo DIR] [options]\n"
                     "scalebench compare BASE CANDIDATE [--repo DIR] --compose [FILE] [--config FILE] [--rounds 1..9]\n"
                     "  Compose path is relative to each Git snapshot. Add --service NAME to build only that\n"
                     "  service from Git with a fixed Compose file on disk.\n"
                     "  compare: --report FILE.html [--project NAME] saves an interactive offline chart.\n"
                     "scalebench optimize (--image IMAGE | --config FILE) [--replicas 3] [--rounds 3] [options]\n"
                     "  --strategies rr,least,p2c,random,shuffle,ewma,wrr,wleast\n"
                     "  --weights 3,2,1 (one per replica, required for wrr and wleast)\n"
                     "Options: --port 80 --endpoint / --rps 10 --duration 5\n"
                     "  --readiness-timeout SECONDS   1..600 (Compose 90, standalone 15)\n"
                     "  --monitor   Sample container CPU and RAM during HTTP trials\n"
                     "  compare: --fail-on-p95-regression PCT --fail-on-p99-regression PCT\n"
                     "           --fail-on-throughput-regression PCT (optional overall limits)\n"
                     "  --concurrency N   Max requests in flight across all targets (1..4096, default 32, capacity 128)\n"
                     "  --config FILE replaces traffic flags. For run, use services[] for multiple images.\n"
                     "  Mix GET paths: --endpoint /a --endpoint /b --endpoint-weights 7,3\n"
                     "  Replace --rps and --duration with --stages 10:5,50:10 (RPS:seconds)\n";
#endif
        return 0;
    }
    try {
        auto options = scalebench::parse_arguments(argc, argv);
        if (options.mode == scalebench::Mode::Import) {
            scalebench::import_log(options.import_settings);
            return 0;
        }
        if (options.mode == scalebench::Mode::Simulate) {
            scalebench::SimulationRunner{}.run();
            return 0;
        }
#ifdef SCALEBENCH_HTTP
        std::signal(SIGINT, interrupt);
        std::signal(SIGTERM, interrupt);
        if (options.mode == scalebench::Mode::Optimize) {
            bool success = scalebench::optimize(options, interrupted);
            return interrupted ? 130 : (success ? 0 : 1);
        }
        if (options.mode == scalebench::Mode::Compare) {
            bool success = scalebench::compare(options, interrupted);
            return interrupted ? 130 : (success ? 0 : 1);
        }
        if (options.mode == scalebench::Mode::Capacity) {
            bool success = scalebench::run_capacity(options, interrupted);
            return interrupted ? 130 : (success ? 0 : 1);
        }
        auto result = scalebench::run_benchmark(options, interrupted).result;
        if (interrupted) return 130;
        result.print();
        return result.success() ? 0 : 1;
#else
        std::cerr << "run, capacity, compare and optimize require a Linux build with libcurl.\n";
        return 1;
#endif
    } catch (const std::exception& e) {
        std::cerr << "ScaleBench: " << e.what() << '\n';
        return interrupted ? 130 : 1;
    }
}
