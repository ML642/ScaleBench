#pragma once

#include <chrono>
#include <optional>
#include <vector>

namespace scalelab {

using SimTime = std::chrono::milliseconds;

struct Event {
    SimTime at;
    int id;
};

class EventQueue {
public:
    void push(Event event);
    std::optional<Event> pop();

private:
    std::vector<Event> events_;
};

} // namespace scalelab
