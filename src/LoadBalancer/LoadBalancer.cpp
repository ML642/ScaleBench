#include "LoadBalancer.hpp"
#include <stdexcept>

namespace scalebench {
    LoadBalancer::LoadBalancer(
        std::size_t service_count,
        SimTime processing_time
    ){
        if(service_count == 0){
            throw std::invalid_argument("Sevice count must be a positive integer");
        }

        services_.reserve(service_count);

        for(std::size_t i = 0; i < service_count; ++i){
            services_.emplace_back(processing_time, i);
        }
    }


    void LoadBalancer::handle_event(
        const Event& event,
        SimulationEngine& engine
    ){
        switch(event.type){
            case EventType::RequestArrival:
            {
                services_[next_index_].handle_event(event,engine);

                next_index_ = (next_index_ + 1) % services_.size();

                break;
            }


            case EventType::RequestCompleted:
            {
                services_.at(event.service_id).handle_event(event,engine);

                break;
            }
        }
    }
}

