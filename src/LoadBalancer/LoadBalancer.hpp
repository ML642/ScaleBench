#pragma once

#include "Strategy.hpp"
#include "../Service/Service.hpp"
#include <deque>
#include <vector>

namespace scalebench {

class LoadBalancer {
public:
    LoadBalancer(std::size_t service_count, SimTime processing_time,
                 Strategy strategy = Strategy::RoundRobin, std::span<const unsigned> weights = {});
    void handle_event(const Event& event, SimulationEngine& engine);

private:
    std::vector<Service> services_;
    std::vector<unsigned> active_;
    std::vector<std::deque<SimTime>> arrivals_;
    std::unique_ptr<ILoadBalancingStrategy> strategy_;
};

}
