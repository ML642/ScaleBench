#include "Service/Service.hpp"
#include "Metrics/MetricsCollector.hpp"

#include <iostream>

using namespace std::chrono_literals;

int main(){
    using namespace scalelab;

    SimulationEngine engine;
    Service service{20ms};
    MetricsCollector metrics;

    engine.schedule({0ms,1,EventType::RequestArrival});
    
    engine.schedule({5ms,2,EventType::RequestArrival});
    
    engine.schedule({10ms,3,EventType::RequestArrival});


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
        service.handle_event(*event, engine);
    }


    std::cout << "\n-- Simulation Report --- \n";
    std::cout << "Completed Requests: " << metrics.completed_requests() << '\n';
    std::cout << "Average latency: " << metrics.average_latency_ms() << " ms\n";
}