#pragma once

#include "../event_queue.hpp"

namespace scalelab {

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
// namespace  scalelab