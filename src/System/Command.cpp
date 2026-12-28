#include "Command.hpp"

#include <cerrno>
#include <cstring>
#include <memory>
#include <spawn.h>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace scalebench {

// Pass arguments directly to Git and Docker. Keep stderr on the terminal.
void run_command(std::vector<std::string> args, FILE* input, FILE* output) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error) throw std::runtime_error(std::strerror(error));

    pid_t pid;
    if (input) error = posix_spawn_file_actions_adddup2(&actions, fileno(input), STDIN_FILENO);
    if (!error && output)
        error = posix_spawn_file_actions_adddup2(&actions, fileno(output), STDOUT_FILENO);
    if (!error) error = posix_spawnp(&pid, argv.front(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error) throw std::runtime_error("Cannot start " + args.front() + ": " + std::strerror(error));

    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) throw std::runtime_error("Cannot wait for " + args.front());
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error(args.front() + " " + args.at(1) + " failed");
}

std::string command_output(std::vector<std::string> args) {
    auto close = [](FILE* file) { std::fclose(file); };
    std::unique_ptr<FILE, decltype(close)> output(std::tmpfile(), close);
    if (!output) throw std::runtime_error("Cannot create command output file");
    run_command(std::move(args), nullptr, output.get());
    std::rewind(output.get());
    char line[256];
    if (!std::fgets(line, sizeof(line), output.get()))
        throw std::runtime_error("Missing command output");
    return std::string(line, std::strcspn(line, "\r\n"));
}

}
