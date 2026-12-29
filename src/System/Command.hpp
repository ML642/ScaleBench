#pragma once

#include <cstdio>
#include <csignal>
#include <string>
#include <vector>

namespace scalebench {

void run_command(std::vector<std::string> args, FILE* input = nullptr, FILE* output = nullptr,
                 const volatile std::sig_atomic_t* interrupted = nullptr);
std::string command_text(std::vector<std::string> args, FILE* input = nullptr);
std::string command_output(std::vector<std::string> args);

}
