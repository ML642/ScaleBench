#include "Service.hpp"

namespace scalelab {

    Service::Service(SimTime processing_time): 
     processing_time_(processing_time){

    }

    void Service::handle_event(const Event& event, SimulationEngine& engine){
        switch (event.type)
        {
        case EventType::RequestArrival:
            if(busy_){
                pending_requests_.push(event.id);
                break;
            };
            busy_ = true;

            engine.schedule({
                engine.current_time() + processing_time_,
                event.id,
                EventType::RequestCompleted
            });
            break;

        case EventType::RequestCompleted:
            if(pending_requests_.empty()){
                busy_ = false;
            }
            else{

                int id = pending_requests_.front();
                pending_requests_.pop();

                engine.schedule({
                    engine.current_time() + processing_time_,
                    id,
                    EventType::RequestCompleted
                });
            }
            break;
        default:
            break;
        }      
    }
}