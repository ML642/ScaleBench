#pragma once

#include <cstddef>
#include <chrono>
#include <optional>
#include <vector>

namespace scalebench {

using SimTime = std::chrono::milliseconds;


enum class EventType {
    RequestArrival,
    RequestCompleted,
};


struct Event {
    SimTime at;
    int id;
    EventType type;
    std::size_t service_id{0};
};

class EventQueue {
    public:
        void push(Event event);
        std::optional<Event> pop();

    private:
        std::vector<Event> events_;
};

} // namespace scalebench
