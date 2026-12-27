#include "BenchmarkRunner.hpp"
#include "Config/ArgumentParser.hpp"

#include <csignal>
#include <exception>
#include <iostream>
#include <string_view>

namespace {
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int) { interrupted = 1; }
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "scalebench run --image IMAGE [--port 80] [--endpoint /] "
                     "[--rps 10] [--duration 5]\n";
        return 0;
    }
    try {
        auto options = scalebench::parse_arguments(argc, argv);
        std::signal(SIGINT, interrupt);
        std::signal(SIGTERM, interrupt);
        bool success = scalebench::run_benchmark(options, interrupted);
        return interrupted ? 130 : (success ? 0 : 1);
    } catch (const std::exception& e) {
        std::cerr << "ScaleBench: " << e.what() << '\n';
        return interrupted ? 130 : 1;
    }
}
