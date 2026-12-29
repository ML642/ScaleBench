#include "Compose.hpp"
#include "System/Command.hpp"

#include <nlohmann/json.hpp>
#include <charconv>
#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace scalebench {
namespace {
using Json = nlohmann::json;

struct Route {
    std::size_t service;
    int port;
    bool found = false;
};
using Routes = std::map<std::string, Route>;

int target_port(const Json& definition, const ServiceConfig& service) {
    if (service.port) return service.port;

    const auto ambiguous = std::invalid_argument("Set port for " + service.name +
                                                " in the scenario (expected one TCP port in ports or expose)");
    std::set<int> ports;
    if (definition.contains("ports")) {
        for (const auto& port : definition.at("ports"))
            if (port.value("protocol", "tcp") == "tcp") ports.insert(port.at("target").get<int>());
    }
    if (ports.empty() && definition.contains("expose")) {
        for (const auto& item : definition.at("expose")) {
            std::string_view value = item.get_ref<const std::string&>();
            if (value.ends_with("/udp") || value.ends_with("/sctp")) continue;
            if (value.ends_with("/tcp")) value.remove_suffix(4);
            int port = 0;
            const auto end = value.data() + value.size();
            const auto [ptr, error] = std::from_chars(value.data(), end, port);
            if (error != std::errc{} || ptr != end) throw ambiguous;
            ports.insert(port);
        }
    }
    if (ports.size() != 1 || *ports.begin() < 1 || *ports.begin() > 65535) throw ambiguous;
    return *ports.begin();
}

// Supply a second Compose file on stdin. Retain the original build paths,
// environment and dependencies, replacing only the host port bindings.
std::string port_override(const Json& definitions, const std::vector<ServiceConfig>& services,
                          Routes& routes) {
    for (std::size_t i = 0; i < services.size(); ++i) {
        const auto& service = services[i];
        if (!definitions.contains(service.name))
            throw std::invalid_argument("Unknown or inactive Compose service: " + service.name);
        const auto& definition = definitions.at(service.name);
        routes.emplace(service.name, Route{i, target_port(definition, service)});
    }

    std::ostringstream yaml;
    yaml << "services:\n";
    for (const auto& [name, definition] : definitions.items()) {
        const auto route = routes.find(name);
        if (definition.value("network_mode", "") == "host")
            throw std::invalid_argument("Host networking is unsupported for " + name);
        if (route == routes.end() && !definition.contains("ports")) continue;
        yaml << "  " << Json(name).dump() << ":\n    ports: !override [";
        if (route != routes.end())
            yaml << "{target: " << route->second.port << ", host_ip: '127.0.0.1'}";
        yaml << "]\n";
    }
    return yaml.str();
}

// Fail before up if the plugin merged old port mappings instead of replacing them.
void check_bindings(const Json& definitions, const Routes& routes) {
    for (const auto& [name, definition] : definitions.items()) {
        const auto route = routes.find(name);
        const auto ports = definition.value("ports", Json::array());
        if (route == routes.end() && ports.empty()) continue;
        if (route != routes.end() && ports.size() == 1) {
            const auto& port = ports.front();
            if (port.at("target") == route->second.port && port.value("protocol", "tcp") == "tcp" &&
                port.value("host_ip", "") == "127.0.0.1" && !port.contains("published")) continue;
        }
        throw std::runtime_error("Cannot isolate ports for " + name + ". Use Docker Compose with !override support");
    }
}

std::vector<HttpTarget> discover(const std::string& output, Routes& routes) {
    std::vector<HttpTarget> targets;
    auto visit = [&](const Json& container) {
        const auto name = container.at("Service").get<std::string>();
        auto route = routes.find(name);
        if (route == routes.end() || container.at("State") != "running") return;
        for (const auto& binding : container.at("Publishers")) {
            if (binding.at("TargetPort") != route->second.port || binding.at("Protocol") != "tcp" ||
                binding.at("URL") != "127.0.0.1") continue;
            const int port = binding.at("PublishedPort").get<int>();
            if (port < 1 || port > 65535) continue;
            targets.push_back({"http://127.0.0.1:" + std::to_string(port), route->second.service});
            route->second.found = true;
            std::cout << name << " | " << container.at("Name").get<std::string>() << " | "
                      << targets.back().origin << " -> " << route->second.port << "/tcp\n";
            return;
        }
        throw std::runtime_error("Missing loopback port for Compose service " + name);
    };

    // Compose versions emit either JSON Lines or a single JSON array.
    std::istringstream input(output);
    while ((input >> std::ws) && !input.eof()) {
        Json row;
        input >> row;
        if (row.is_array()) {
            for (const auto& container : row) visit(container);
        } else visit(row);
    }
    for (const auto& [name, route] : routes)
        if (!route.found) throw std::runtime_error("No running Compose container for " + name);
    return targets;
}
}

ComposeProject::ComposeProject(std::string file) : file_(std::move(file)) {
    std::random_device random;
    project_ = "scalebench-" + std::to_string(random()) + "-" + std::to_string(random());
}

std::vector<std::string> ComposeProject::command(std::initializer_list<std::string> args) const {
    std::vector<std::string> cmd{"docker", "compose", "-p", project_, "-f", file_};
    cmd.insert(cmd.end(), args);
    return cmd;
}

std::vector<HttpTarget> ComposeProject::start(const std::vector<ServiceConfig>& services,
                                              const volatile std::sig_atomic_t& interrupted) {
    Routes routes;
    try {
        const auto config = Json::parse(command_text(command({"config", "--format", "json"})));
        const auto yaml = port_override(config.at("services"), services, routes);
        auto close = [](FILE* file) { std::fclose(file); };
        std::unique_ptr<FILE, decltype(close)> input(std::tmpfile(), close);
        if (!input || std::fwrite(yaml.data(), 1, yaml.size(), input.get()) != yaml.size() ||
            std::fseek(input.get(), 0, SEEK_SET) != 0)
            throw std::runtime_error("Cannot prepare Compose port bindings");

        const auto merged = command_text(command({"-f", "-", "config", "--format", "json"}), input.get());
        check_bindings(Json::parse(merged).at("services"), routes);
        if (std::fseek(input.get(), 0, SEEK_SET) != 0)
            throw std::runtime_error("Cannot rewind Compose port bindings");
        if (interrupted) return {};
        std::cout << "Compose project " << project_ << std::endl;
        started_ = true; // Even a failed up can leave a network and some containers.
        run_command(command({"-f", "-", "up", "--detach", "--wait", "--wait-timeout", "60"}),
                    input.get(), nullptr, &interrupted);
        if (interrupted) return {};
        return discover(command_text(command({"ps", "--format", "json"})), routes);
    } catch (const Json::exception&) {
        // A parser diagnostic can include values from the resolved environment.
        throw std::runtime_error("Unexpected Docker Compose JSON output");
    }
}

void ComposeProject::stop() {
    if (!started_) return;
    run_command(command({"down"}));
    started_ = false;
}

ComposeProject::~ComposeProject() {
    try {
        stop();
    } catch (const std::exception& e) {
        std::cerr << "Cleanup failed for Compose project " << project_ << ": " << e.what() << '\n';
    }
}

}
