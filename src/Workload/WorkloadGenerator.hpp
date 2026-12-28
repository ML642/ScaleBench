#pragma once

#include "../SimulationEngine/SimulationEngine.hpp"

namespace scalebench{
    class WorkloadGenerator { 
        public: 
            void generate(
                SimulationEngine& engine,
                int requests_per_second,
                SimTime duration
            );

            
    };
}