#pragma once

#include "NginxImport.hpp"
#include "Workload/TrafficPlan.hpp"
#include <string>
#include <vector>

namespace scalebench {

    enum class Mode {
        Simulate,
        Import,
        Run,
        Compare,
        Optimize
    };

    struct Options {
        Mode mode = Mode::Run;
        std::string image;
        std::string repo = ".";
        std::string baseline;
        std::string candidate;
        Traffic traffic;
        NginxImport import_settings;

        int port = 80;
        int replicas = 3;
        std::vector<unsigned> weights;
        std::vector<std::string> strategies;
        int rounds = 3;
    };

}