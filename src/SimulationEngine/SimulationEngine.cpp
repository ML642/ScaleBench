#include "SimulationEngine.hpp"

#include <stdexcept>

namespace scalebench{
    void SimulationEngine::schedule(Event event){
        // dont allow the engine to schedult past events
        if(event.at < current_time_){
            throw std::invalid_argument("Cannot schedule an event in the past");
        }
        events_.push(event);
    }


    SimTime SimulationEngine::current_time() const{
        return current_time_;
    } 



    std::optional<Event> SimulationEngine::step(){
        auto event = events_.pop();

        if(!event){
            return std::nullopt;
        }

        current_time_ = event->at;   
        return event;
    }
}