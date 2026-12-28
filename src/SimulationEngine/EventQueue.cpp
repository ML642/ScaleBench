#include "EventQueue.hpp"

#include <cstddef>

namespace scalebench {

void EventQueue::push(Event event) {
    events_.push_back(event);
}

std::optional<Event> EventQueue::pop() {
    if (events_.empty()) {
        return std::nullopt;
    }

    std::size_t earliest = 0;
    for (std::size_t i = 1; i < events_.size(); ++i) {
        if (events_[i].at < events_[earliest].at) {
            earliest = i;
        }
    }

    // Copy the event before removing it from the vector.
    Event next = events_[earliest];
    events_.erase(events_.begin() + earliest);
    return next;
}

} // namespace scalebench
