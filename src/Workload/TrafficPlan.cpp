#include "TrafficPlan.hpp"
#include "LoadBalancer/Strategy.hpp"

#include <algorithm>
#include <random>
#include <sstream>

namespace scalebench {

int Traffic::duration() const {
    int total = 0;
    for (auto stage : stages) total += stage.seconds;
    return total;
}

std::string Traffic::describe() const {
    std::ostringstream out;
    for (std::size_t i = 0; i < stages.size(); ++i) {
        if (i) out << " -> ";
        out << stages[i].rps << " RPS for " << stages[i].seconds << " s";
    }
    return out.str();
}

std::vector<ScheduledRequest> schedule(const Traffic& traffic) {
    using namespace std::chrono;
    std::vector<ScheduledRequest> plan;
    int total = 0;
    for (auto stage : traffic.stages) total += stage.rps * stage.seconds;
    plan.reserve(total);

    // Keep weighted counts across stages. Shuffle within each second so a periodic
    // path sequence does not always send a given path to the same RR replica.
    std::mt19937 random(42);
    auto picker = make_strategy(Strategy::WeightedRoundRobin, 42, traffic.weights);
    const std::vector<unsigned> idle(traffic.endpoints.size());
    seconds start{0};
    for (std::size_t index = 0; index < traffic.stages.size(); ++index) {
        const auto stage = traffic.stages[index];
        const auto end = start + seconds(stage.seconds);
        std::vector<std::size_t> paths(stage.rps);
        for (; start < end; start += seconds(1)) {
            if (traffic.endpoints.size() > 1) {
                for (auto& index : paths) index = picker->select(idle);
                std::shuffle(paths.begin(), paths.end(), random);
            }
            for (int i = 0; i < stage.rps; ++i) {
                auto offset = start + nanoseconds(i * 1000000000LL / stage.rps);
                plan.push_back({offset, end, paths[i], index});
            }
        }
    }
    return plan;
}

}
