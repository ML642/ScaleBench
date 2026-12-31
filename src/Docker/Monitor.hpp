#pragma once

#include "Metrics/Resources.hpp"
#include <thread>
#include <vector>

namespace scalebench {

class Monitor {
public:
    Monitor(bool enabled, const std::vector<std::string>& containers);
    Resources finish();

private:
    Resources usage_;
    std::string warning_;
    std::jthread worker_; // Join before releasing the data, including on exceptions.
};

}
