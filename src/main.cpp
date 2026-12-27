#include "Service/Service.hpp"
#include "Metrics/MetricsCollector.hpp"
#include "Workload/WorkloadGenerator.hpp"
#include "LoadBalancer/LoadBalancer.hpp"

#include <iostream>

using namespace std::chrono_literals;

#include "Simulation/SimulationRunner.hpp"

int main() {
    scalelab::SimulationRunner runner;
    runner.run();

    return 0;
}