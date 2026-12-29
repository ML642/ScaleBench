#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace scalebench {

struct Stage {
    int rps;
    int seconds;
};

struct Endpoint {
    std::string path;
    std::string method = "GET";
    std::vector<std::string> headers{};
    std::optional<std::string> body{};
    std::size_t service = 0;
};

struct Traffic {
    std::vector<Endpoint> endpoints;
    Endpoint readiness;
    std::vector<unsigned> weights;
    std::vector<Stage> stages;

    int duration() const;
    std::string describe() const;
};

struct ScheduledRequest {
    std::chrono::nanoseconds offset;
    std::chrono::seconds deadline;
    std::size_t endpoint;
    std::size_t stage;
};

std::vector<ScheduledRequest> schedule(const Traffic& traffic);

}
