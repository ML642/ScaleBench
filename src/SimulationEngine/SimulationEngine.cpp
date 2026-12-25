#include "SimulationEngine.hpp"

namespace scalelab{

    void SimulationEngine::schedule(Event event){
        events_.push(event);
    }


    SimTime SimulationEngine::current_time() const{
        return current_time_;
    } 
}