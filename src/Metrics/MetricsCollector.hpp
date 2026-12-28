#pragma once

#include "SimulationEngine/EventQueue.hpp"
#include <unordered_map>
#include <vector>

namespace scalebench{

    class MetricsCollector{
        private:
            std::unordered_map<int,SimTime> arrival_times_;
            std::vector<SimTime> latencies_;
        public:
            void record_arrival( int request_id , SimTime time);
            void record_compeletion(int request_id, SimTime time);

            double average_latency_ms() const;
            std::size_t completed_requests() const;

            double min_latency_ms() const;
            double max_latency_ms() const;

            double percentile_latency_ms(double percentile) const;
            double throughput(SimTime duration) const;
    };
}

