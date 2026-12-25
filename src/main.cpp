#include "Service/Service.hpp"

#include <iostream>

using namespace std::chrono_literals;

int main(){
    using namespace scalelab;

    SimulationEngine engine;
    Service service{20ms};

    engine.schedule({0ms,1,EventType::RequestArrival});
    
    engine.schedule({5ms,2,EventType::RequestArrival});
    
    engine.schedule({10ms,3,EventType::RequestArrival});


    while(auto event = engine.step()){
        std::cout << event->at.count() <<"ms | request"
                << event->id
                << (event->type == EventType::RequestArrival ? " arrived" : " completed")
                << std::endl;

        service.handle_event(*event, engine);
    }
}