#pragma once 

#include "../SimulationEngine/SimulationEngine.hpp"
#include <queue>

namespace scalelab { 

    class Service{
        private:
            SimTime processing_time_;
            bool busy_{false};
            std::queue<int> pending_requests_;
        public:
            explicit Service(SimTime processing_time);

            void handle_event(const Event& even, SimulationEngine& engine);
    };
}