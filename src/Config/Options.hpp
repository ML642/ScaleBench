#pragma once

#include <string>

namespace scalebench {

    struct Options {
        std::string mode = "run";
        std::string image;
        std::string path = "/";

        int port = 80;
        int rps = 10;
        int seconds = 5;
    };

}