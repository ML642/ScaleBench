#pragma once

#include <string>

namespace scalebench {

    enum class Mode {
        Simulate,
        Run,
        Compare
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
    };

}