#include "LoadBalancer.hpp"
#include <stdexcept>

namespace scalebench {

LoadBalancer::LoadBalancer(std::size_t count, SimTime processing_time, Strategy strategy,
                           std::span<const unsigned> weights)
    : active_(count), strategy_(make_strategy(strategy, 42, weights)) {
    if (!count) throw std::invalid_argument("Expected at least one service");
    if (strategy == Strategy::LatencyEwma) arrivals_.resize(count);
    services_.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        services_.emplace_back(processing_time, i);
}

void LoadBalancer::handle_event(const Event& event, SimulationEngine& engine) {
    if (event.type == EventType::RequestArrival) {
        const auto index = strategy_->select(active_);
        ++active_[index];
        if (!arrivals_.empty()) arrivals_[index].push_back(event.at);
        services_[index].handle_event(event, engine);
    } else {
        auto& pending = active_.at(event.service_id);
        if (!pending) throw std::logic_error("Unexpected completion");
        --pending;
        if (!arrivals_.empty()) {
            // Each simulated service completes requests in FIFO order.
            auto& fifo = arrivals_[event.service_id];
            strategy_->observe(event.service_id, (event.at - fifo.front()).count());
            fifo.pop_front();
        }
        services_[event.service_id].handle_event(event, engine);
    }
}

}
