#include "Container.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <memory>
#include <spawn.h>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

// the variable was created outside of the file
extern char** environ;

namespace scalebench {


namespace {

// POSIX errno check
void check(int error) {
    if (error) throw std::runtime_error(std::strerror(error));
}

// takes the command,for example
// docker run -d nginx:alpine
// returns the exit string
std::string docker(std::vector<std::string> args) {
    std::vector<char*> argv;

    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);

    // getting ready the format for the file
    auto closeFile = [](FILE* file) { std::fclose(file); };


    // preparing the output file
    std::unique_ptr<FILE, decltype(closeFile)> output(std::tmpfile(), closeFile);

    if (!output) throw std::runtime_error("Cannot create Docker output file");

    posix_spawn_file_actions_t actions;
    check(posix_spawn_file_actions_init(&actions));
    pid_t pid;
    int error = posix_spawn_file_actions_adddup2(&actions, fileno(output.get()), STDOUT_FILENO);
    if (!error) error = posix_spawnp(&pid, "docker", &actions, nullptr, argv.data(), environ);

    posix_spawn_file_actions_destroy(&actions);
    if (error) throw std::runtime_error(std::string("Cannot start docker: ") + std::strerror(error));

    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) throw std::runtime_error("Cannot wait for Docker");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        throw std::runtime_error("docker " + args.at(1) + " failed");


    // reading the output 
    std::rewind(output.get());

    char line[256];
    if (!std::fgets(line, sizeof(line), output.get()))
        throw std::runtime_error("Missing Docker output");

    return std::string(line, std::strcspn(line, "\r\n"));
}

}

Container::Container(const std::string& image, int port) {
    id_ = docker({"docker", "run", "--detach", "--rm", "--memory=256m",
                  "--cpus=1", "--pids-limit=128", "--security-opt=no-new-privileges",
                  "--publish", "127.0.0.1::" + std::to_string(port), "--", image});
}

std::string Container::url(int port, const std::string& path) const {
    auto address = docker({"docker", "port", id_, std::to_string(port) + "/tcp"});

    if (!address.starts_with("127.0.0.1:"))
        throw std::runtime_error("Expected a loopback port");
    return "http://" + address + path;
}

void Container::remove() {
    if (id_.empty()) return;
    docker({"docker", "rm", "--force", id_});
    id_.clear();
}


// clean up
Container::~Container() {
    try {
        remove();
    } catch (const std::exception& e) {
        std::cerr << "Cleanup failed for " << id_ << ": " << e.what() << '\n';
    }
}

}
