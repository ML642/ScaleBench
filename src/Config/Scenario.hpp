#pragma once

#include "Options.hpp"
#include <istream>

namespace scalebench {
void parse_scenario(std::istream& input, Options& options);
void load_scenario(const std::string& path, Options& options);
}
