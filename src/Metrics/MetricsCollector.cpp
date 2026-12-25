#include "MetricsCollector.hpp"


namespace scalelab{
    void MetricsCollector::record_arrival(int request_id, SimTime time){
        arrival_times_[request_id] = time;
    }

    void MetricsCollector::record_compeletion(int request_id, SimTime time){
        auto it = arrival_times_.find(request_id);

        if(it == arrival_times_.end()){
            return;
        }

        SimTime arrival_time = it->second;

        latencies_.push_back(time -arrival_time);
        arrival_times_.erase(it);

    }      

    double MetricsCollector::average_latency_ms() const{
        double sum = 0.0;
        
        if(latencies_.empty()){
            return 0.0;
        }

        for( const auto& latency : latencies_){
            sum += latency.count();
        }

        return sum / latencies_.size();
    }

    std::size_t MetricsCollector::completed_requests() const { 
        return latencies_.size();
    }
}