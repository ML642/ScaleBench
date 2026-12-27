#include "Service/Service.hpp"
#include "Metrics/MetricsCollector.hpp"
#include "Workload/WorkloadGenerator.hpp"
#include "LoadBalancer/LoadBalancer.hpp"

#include <iostream>

using namespace std::chrono_literals;

int main(){
    using namespace scalelab;

    SimulationEngine engine;
    LoadBalancer balancer{3, 20ms};
    MetricsCollector metrics;

    // engine.schedule({0ms,1,EventType::RequestArrival});

    // engine.schedule({5ms,2,EventType::RequestArrival});

    // engine.schedule({10ms,3,EventType::RequestArrival});

    WorkloadGenerator generator;
    generator.generate(engine, 100, 10s);

    while(auto event = engine.step()){
        std::cout << event->at.count() <<"ms | request"
                  << event->id
                  << (event->type == EventType::RequestArrival ? " arrived" : " completed")
                  << std::endl;
        if (event->type == EventType::RequestArrival) {
            metrics.record_arrival(event->id, event->at);
        } else {
            metrics.record_compeletion(event->id, event->at);
        }
        balancer.handle_event(*event, engine);
    }


    std::cout << "\n-- Simulation Report --- \n";
    std::cout << "Min latency: " << metrics.min_latency_ms() << " ms\n";
    std::cout << "Max latency: " << metrics.max_latency_ms() << " ms\n";

    std::cout << "Completed Requests: " << metrics.completed_requests() << '\n';
    std::cout << "Average latency: " << metrics.average_latency_ms() << " ms\n";

    std::cout << "P95 latency: "
          << metrics.percentile_latency_ms(95) << " ms\n";

    std::cout << "P99 latency: "
          << metrics.percentile_latency_ms(99) << " ms\n";

    std::cout << "Throughput: "
          << metrics.throughput(engine.current_time())
          << " RPS\n";
}