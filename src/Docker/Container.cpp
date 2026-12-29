#include "Container.hpp"
#include "System/Command.hpp"

#include <iostream>
#include <stdexcept>
#include <random>
#include <unistd.h>

namespace scalebench {

Network::Network() {
    auto name = "scalebench-" + std::to_string(getpid()) + "-" + std::to_string(std::random_device{}());
    id_ = command_output({"docker", "network", "create", name});
}

Network::~Network() {
    try {
        command_output({"docker", "network", "rm", id_});
    } catch (const std::exception& e) {
        std::cerr << "Network cleanup failed for " << id_ << ": " << e.what() << '\n';
    }
}

Container::Container(const std::string& image, int port, const Network* network, const std::string& alias) {
    std::vector<std::string> args{"docker", "run", "--detach", "--rm", "--memory=256m",
        "--cpus=1", "--pids-limit=128", "--security-opt=no-new-privileges",
        "--publish", "127.0.0.1::" + std::to_string(port)};
    if (network) args.insert(args.end(), {"--network", network->id(), "--network-alias", alias});
    args.insert(args.end(), {"--", image});
    id_ = command_output(std::move(args));
}

std::string Container::url(int port, const std::string& path) const {
    auto address = command_output({"docker", "port", id_, std::to_string(port) + "/tcp"});

    if (!address.starts_with("127.0.0.1:"))
        throw std::runtime_error("Expected a loopback port");
    return "http://" + address + path;
}

void Container::remove() {
    if (id_.empty()) return;
    command_output({"docker", "rm", "--force", id_});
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
