#pragma once

#include "EventQueue.hpp"

namespace scalebench {

    class SimulationEngine{
        private:
            
            SimTime current_time_{0};
            EventQueue events_;

        public: 
            void schedule(Event event);
            std::optional<Event> step();
            SimTime current_time() const;
    
        };


}
// namespace  scalebench