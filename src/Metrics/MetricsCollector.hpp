#pragma once 

#include "../event_queue.hpp"
#include <unordered_map>
#include <vector>

namespace scalelab{

    class MetricsCollector{
        private:
            std::unordered_map<int,SimTime> arrival_times_;
            std::vector<SimTime> latencies_;
        public:
            void record_arrival( int request_id , SimTime time);
            void record_compeletion(int request_id, SimTime time);

            double average_latency_ms() const;
            std::size_t completed_requests() const;
            
    };
}

