#pragma once

#include <string>
#include <vector>

namespace scalebench {

    enum class Mode {
        Simulate,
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
        std::string path = "/";

        int port = 80;
        int rps = 10;
        int seconds = 5;
        int replicas = 3;
        std::vector<unsigned> weights;
        std::vector<std::string> strategies;
        int rounds = 3;
    };

}