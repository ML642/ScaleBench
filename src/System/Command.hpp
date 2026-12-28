#pragma once

#include <cstdio>
#include <string>
#include <vector>

namespace scalebench {

void run_command(std::vector<std::string> args, FILE* input = nullptr, FILE* output = nullptr);
std::string command_output(std::vector<std::string> args);

}
