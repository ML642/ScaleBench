# Event queue

The event queue stores events with a virtual timestamp in milliseconds and an integer identifier. `push` adds an event; `pop` removes and returns the event with the earliest timestamp. Events with the same timestamp are returned in insertion order. An empty queue returns `std::nullopt`.

The current implementation uses a vector and scans it when removing an event. This keeps the initial implementation simple, but removal takes linear time. Events do not yet contain simulation actions.
