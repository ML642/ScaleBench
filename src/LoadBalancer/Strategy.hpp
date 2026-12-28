#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <stdexcept>

namespace scalebench {

enum class Strategy {
    RoundRobin, LeastRequests, PowerOfTwo, Random, Shuffle, LatencyEwma,
    WeightedRoundRobin, WeightedLeastRequests
};

class ILoadBalancingStrategy {
public:
    virtual ~ILoadBalancingStrategy() = default;
    virtual void observe(std::size_t, double /* milliseconds */) {}

    // One entry per replica, including queued and in-flight requests.
    std::size_t select(std::span<const unsigned> active) {
        if (active.empty()) throw std::invalid_argument("Expected at least one replica");
        return choose(active);
    }

private:
    virtual std::size_t choose(std::span<const unsigned> active) = 0;
};

std::unique_ptr<ILoadBalancingStrategy> make_strategy(
    Strategy strategy, unsigned seed = 42, std::span<const unsigned> weights = {});

}
