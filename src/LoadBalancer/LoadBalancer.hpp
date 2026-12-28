#pragma once

#include "../Service/Service.hpp"

#include <cstddef>
#include <vector>

namespace scalebench {

    class LoadBalancer{
        private:
            std::vector<Service> services_;
            std::size_t next_index_{0};
        public:
            LoadBalancer(
                std::size_t service_count,
                SimTime processing_time
            );

            void handle_event(
                const Event& event,
                SimulationEngine& engine
            );

    };

}