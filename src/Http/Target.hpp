#pragma once

#include <cstddef>
#include <string>

namespace scalebench {

struct HttpTarget {
    std::string origin;
    std::size_t service = 0;
};

}
