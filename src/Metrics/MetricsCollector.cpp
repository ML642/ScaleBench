#include "MetricsCollector.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>


namespace scalebench{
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


    double MetricsCollector::min_latency_ms() const {
        if(latencies_.empty()){
            return 0.0;
        }

        auto it = std::min_element(
            latencies_.begin(),
            latencies_.end()
        );

        return it->count();
    }

    double MetricsCollector::max_latency_ms() const {
        if(latencies_.empty()){
            return 0.0;
        }

        auto it = std::max_element(
            latencies_.begin(),
            latencies_.end()
        );

        return it->count();
    }

    double MetricsCollector::percentile_latency_ms(double percentile) const{
        if(percentile <= 0 || percentile > 100){
            throw std::invalid_argument("Invalid argument");
        }

        if(latencies_.empty()){
            return 0.0;
        }
        auto sorted = latencies_;

        std::sort(sorted.begin(), sorted.end());

        auto index = static_cast<std::size_t> ( std::ceil ((percentile/100.0) * sorted.size())-1);

        return sorted[index].count();
    }

    double MetricsCollector::throughput(SimTime duration) const{
        if(duration.count() <= 0){
            return  0.0;
        }
        return completed_requests() * 1000.0 / duration.count();
    }
}