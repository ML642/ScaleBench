#include "SimulationEngine/EventQueue.hpp"

#include <iostream>

using scalebench::Event;
using scalebench::EventQueue;
using namespace std::chrono_literals;

bool expect_next(EventQueue& queue, Event expected) {
    const auto actual = queue.pop();
    if (actual && actual->at == expected.at && actual->id == expected.id) {
        return true;
    }

    std::cout << "  Expected id " << expected.id << " at " << expected.at.count() << " ms";
    if (actual) {
        std::cout << ", got id " << actual->id << " at " << actual->at.count() << " ms\n";
    } else {
        std::cout << ", got an empty queue\n";
    }
    return false;
}

bool empty_queue() {
    EventQueue queue;
    return !queue.pop();
}

bool one_event() {
    EventQueue queue;
    queue.push({0ms, 42});
    return expect_next(queue, {0ms, 42}) && !queue.pop();
}

bool earliest_first() {
    EventQueue queue;
    queue.push({30ms, 1});
    queue.push({10ms, 9});
    queue.push({20ms, 5});
    return expect_next(queue, {10ms, 9})
        && expect_next(queue, {20ms, 5})
        && expect_next(queue, {30ms, 1})
        && !queue.pop();
}

bool same_time() {
    EventQueue queue;
    queue.push({10ms, 7});
    queue.push({10ms, 2});
    queue.push({5ms, 8});
    queue.push({10ms, 4});
    return expect_next(queue, {5ms, 8})
        && expect_next(queue, {10ms, 7})
        && expect_next(queue, {10ms, 2})
        && expect_next(queue, {10ms, 4})
        && !queue.pop();
}

bool insert_during_simulation() {
    EventQueue queue;
    queue.push({60s, 1});
    queue.push({180s, 2});
    if (!expect_next(queue, {60s, 1})) return false;
    queue.push({65s, 3});
    return expect_next(queue, {65s, 3})
        && expect_next(queue, {180s, 2})
        && !queue.pop();
}

int main() {
    int failures = 0;
    auto check = [&](const char* name, bool passed) {
        std::cout << (passed ? "[PASS] " : "[FAIL] ") << name << '\n';
        if (!passed) ++failures;
    };
    check("empty queue", empty_queue());
    check("remove a single event", one_event());
    check("earliest event first", earliest_first());
    check("insertion order for equal timestamps", same_time());
    check("schedule a new event while running", insert_during_simulation());
    return failures == 0 ? 0 : 1;
}
