#include "WorkloadGenerator.hpp"
#include <stdexcept>

namespace scalelab{

    void WorkloadGenerator::generate(
        SimulationEngine& engine,
        int requests_per_second,
        SimTime duration
    ){
        if(requests_per_second <= 0 || duration <= SimTime(0)){
            throw std::invalid_argument("Invalid workload parameters");
        }

        auto total_requests = duration.count() * requests_per_second / 1000;

        SimTime start_time = engine.current_time();
    
        for(int i = 0; i < total_requests; ++i){
            SimTime offset{i * 1000LL / requests_per_second};

            engine.schedule({
                    start_time + offset,
                    i+1,
                    EventType::RequestArrival
            });
        }
    }
}