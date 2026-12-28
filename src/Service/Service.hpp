#pragma once

#include "../SimulationEngine/SimulationEngine.hpp"
#include <queue>

namespace scalebench {

    class Service{
        private:
            SimTime processing_time_;
            bool busy_{false};
            std::queue<int> pending_requests_;

            std::size_t service_id_;
        public:
            explicit Service(SimTime processing_time, std::size_t service_id = 0 );

            void handle_event(const Event& even, SimulationEngine& engine);
    };
}