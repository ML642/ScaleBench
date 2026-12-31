#include "Compose.hpp"
#include "Config/RouteDiscovery.hpp"
#include "Http/HttpClient.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>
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

int parse_port(std::string_view value) {
    int result = 0;
    const auto end = value.data() + value.size();
    const auto [ptr, error] = std::from_chars(value.data(), end, result);
    return error == std::errc{} && ptr == end && result > 0 && result <= 65535 ? result : 0;
}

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
            const int port = parse_port(value);
            if (!port) throw ambiguous;
            ports.insert(port);
        }
    }
    if (ports.size() != 1 || *ports.begin() < 1 || *ports.begin() > 65535) throw ambiguous;
    return *ports.begin();
}

// Only infer ports from links to services in this project. Never contact an
// address from the environment, or echo an environment value in diagnostics.
std::map<std::string, std::set<int>> http_links(const Json& definitions) {
    std::map<std::string, std::set<int>> links;
    for (const auto& service : definitions) {
        if (!service.contains("environment")) continue;
        for (const auto& entry : service.at("environment")) {
            if (!entry.is_string()) continue;
            std::string_view url = entry.get_ref<const std::string&>();
            if (!url.starts_with("http://")) continue;
            url.remove_prefix(7);
            const auto host = url.substr(0, url.find_first_of("/?#"));
            const auto colon = host.find(':');
            const std::string name(host.substr(0, colon));
            if (!definitions.contains(name)) continue;
            const int port = colon == host.npos ? 80 : parse_port(host.substr(colon + 1));
            if (port) links[name].insert(port);
        }
    }
    return links;
}

std::vector<ServiceConfig> infer_services(const Json& definitions) {
    auto links = http_links(definitions);
    std::vector<ServiceConfig> services;
    const std::set<std::string> infrastructure{
        "rabbitmq", "mongo", "redis", "postgres", "mysql", "mariadb", "memcached",
        "kafka", "zookeeper", "elasticsearch", "opensearch", "minio", "prometheus", "grafana"};
    const std::set<int> other_ports{22, 25, 53, 443, 1433, 3306, 5432, 5672, 6379, 9092, 11211, 15672, 27017};
    for (const auto& [name, service] : definitions.items()) {
        const auto labels = service.value("labels", Json::object());
        const auto enabled = labels.value("scalebench.enabled", "");
        auto image = service.value("image", "");
        image.erase(0, image.rfind('/') + 1);
        image = image.substr(0, image.find_first_of(":@"));
        const bool custom = labels.contains("scalebench.path") || labels.contains("scalebench.port") ||
                            enabled == "true";
        if (!enabled.empty() && enabled != "true" && enabled != "false")
            throw std::invalid_argument("Expected scalebench.enabled=true or false for " + name);
        if (enabled == "false" || (!custom && infrastructure.contains(image))) {
            std::cout << "Dependency: " << name << " (no HTTP load)\n";
            continue;
        }
        ServiceConfig target{name, {}, 0, {}};
        if (labels.contains("scalebench.port")) {
            target.port = parse_port(labels.at("scalebench.port").get<std::string>());
            if (!target.port) throw std::invalid_argument("Invalid scalebench.port for " + name);
        } else if (links[name].size() == 1) {
            target.port = *links[name].begin();
        } else {
            const auto env = service.value("environment", Json::object());
            for (auto key : {"HTTP_PORT", "PORT", "SERVER_PORT"}) {
                if (env.contains(key) && env.at(key).is_string())
                    target.port = parse_port(env.at(key).get<std::string>());
                if (target.port) break;
            }
            if (!target.port && (service.contains("ports") || service.contains("expose"))) {
                try { target.port = target_port(service, target); }
                catch (const std::invalid_argument&) {
                    std::cout << "No unique TCP port for " << name << ". Set scalebench.port to select one.\n";
                }
            }
            if (!target.port && !service.contains("ports") && !service.contains("expose") &&
                (image == "nginx" || image == "httpd")) target.port = 80;
        }
        if (!target.port || (!custom && other_ports.contains(target.port))) {
            if (custom) throw std::invalid_argument("Set scalebench.port for " + name);
            std::cout << "Skipped " << name << " (no HTTP port identified)\n";
            continue;
        }
        if (labels.contains("scalebench.path")) {
            auto path = labels.at("scalebench.path").get<std::string>();
            if (!path.starts_with('/') || path.starts_with("//") || path.find_first_of(" \t\r\n#") != path.npos)
                throw std::invalid_argument("Invalid scalebench.path for " + name);
            target.readiness.path = path;
        }
        services.push_back(std::move(target));
    }
    if (services.empty() || services.size() > 16)
        throw std::invalid_argument("Expected 1..16 HTTP targets. Set scalebench.port / scalebench.enabled labels or use --config.");
    return services;
}

// A project's managed volumes and networks must never reuse a fixed name from
// a deployment file. External resources remain under their owner's control.
void isolate_resources(std::ostringstream& yaml, const Json& config, const std::string& project) {
    for (const auto* kind : {"volumes", "networks"}) {
        if (!config.contains(kind)) continue;
        int index = 0;
        for (const auto& [key, resource] : config.at(kind).items()) {
            if (resource.value("external", false)) continue;
            if (!index) yaml << kind << ":\n";
            yaml << "  " << Json(key).dump() << ":\n    name: "
                 << project << "_" << kind << "_" << ++index << "\n";
        }
    }
}

std::string make_override(const Json& config, const std::vector<ServiceConfig>& services,
                          Routes& routes, const ComposeRevision& revision, const std::string& project, bool isolate) {
    const auto& definitions = config.at("services");
    if (!revision.service.empty() && !definitions.contains(revision.service))
        throw std::invalid_argument("Unknown or inactive --service: " + revision.service);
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
        const bool replace = name == revision.service;
        const bool build = isolate && (replace || definition.contains("build"));
        if (!isolate && route == routes.end() && !definition.contains("ports")) continue;
        yaml << "  " << Json(name).dump() << ":\n";
        if (isolate && definition.contains("container_name"))
            yaml << "    container_name: !reset null\n";
        if (build) {
            // Compose assigns a project-local image name. Never overwrite an
            // application tag, even when the file sets both build and image.
            yaml << "    image: !reset null\n    pull_policy: build\n";
            if (replace)
                yaml << "    build: !override {context: " << Json(revision.root).dump() << "}\n";
            else if (definition.at("build").contains("tags"))
                yaml << "    build:\n      tags: !reset []\n";
        }
        yaml << "    ports: !override [";
        if (route != routes.end())
            yaml << "{target: " << route->second.port << ", host_ip: '127.0.0.1'}";
        yaml << "]\n";
    }
    if (isolate) isolate_resources(yaml, config, project);
    return yaml.str();
}

void check_isolation(const Json& config, const std::string& project, const ComposeRevision& revision) {
    for (const auto* kind : {"volumes", "networks"}) {
        if (!config.contains(kind)) continue;
        for (const auto& [key, resource] : config.at(kind).items())
            if (!resource.value("external", false) &&
                !resource.value("name", "").starts_with(project + "_"))
                throw std::runtime_error("Cannot isolate Compose resource " + key);
    }
    for (const auto& [name, service] : config.at("services").items()) {
        if (service.contains("container_name"))
            throw std::runtime_error("Cannot isolate container " + name);
        if (name == revision.service &&
            (!service.contains("build") || service.at("build").value("context", "") != revision.root))
            throw std::runtime_error("Cannot select Git build context for " + name);
        if (service.contains("build") &&
            (service.contains("image") || !service.at("build").value("tags", Json::array()).empty()))
            throw std::runtime_error("Cannot isolate image tags for " + name);
    }
}

auto override_input(const std::string& yaml) {
    auto close = [](FILE* file) { std::fclose(file); };
    std::unique_ptr<FILE, decltype(close)> input(std::tmpfile(), close);
    if (!input || std::fwrite(yaml.data(), 1, yaml.size(), input.get()) != yaml.size() ||
        std::fseek(input.get(), 0, SEEK_SET) != 0)
        throw std::runtime_error("Cannot prepare Compose override");
    return input;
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

Json container_list(const std::string& output) {
    // Compose versions emit either JSON Lines or a single JSON array.
    std::istringstream input(output);
    Json containers = Json::array();
    while ((input >> std::ws) && !input.eof()) {
        Json row;
        input >> row;
        if (row.is_array()) return row;
        containers.push_back(std::move(row));
    }
    return containers;
}

std::vector<HttpTarget> discover(const Json& rows, Routes& routes, std::vector<std::string>& containers) {
    std::vector<HttpTarget> targets;
    auto visit = [&](const Json& container) {
        const auto name = container.at("Service").get<std::string>();
        if (container.at("State") != "running") return;
        containers.push_back(container.at("Name").get<std::string>());
        auto route = routes.find(name);
        if (route == routes.end()) return;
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

    for (const auto& container : rows) visit(container);
    for (const auto& [name, route] : routes)
        if (!route.found) throw std::runtime_error("No running Compose container for " + name);
    return targets;
}

RouteCandidates candidates(const std::string& origin, const Json& definition, const std::string& file,
                           std::map<std::filesystem::path, RouteCandidates>& cache,
                           const volatile std::sig_atomic_t& interrupted) {
    for (auto path : {"/openapi.json", "/swagger.json", "/v3/api-docs", "/api-docs", "/swagger/v1/swagger.json"}) {
        if (interrupted) return {};
        std::string body;
        if (HttpClient::probe_get(origin, path, &body))
            if (auto routes = openapi_routes(body)) return *routes;
    }
    namespace fs = std::filesystem;
    if (!definition.contains("build")) return {};
    std::error_code error;
    const auto root = fs::canonical(file, error).parent_path();
    if (error) return {};
    const auto context = fs::canonical(root / definition.at("build").value("context", ""), error);
    if (error) return {};
    const auto relative = context.lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..") return {};
    if (!cache.contains(context)) cache.emplace(context, source_routes(context));
    return cache.at(context);
}

void choose_routes(Options& options, std::vector<HttpTarget>& targets, const Json& definitions,
                   const std::string& file, const volatile std::sig_atomic_t& interrupted) {
    std::vector<std::string> origins(options.services.size());
    std::vector<bool> labelled;
    for (const auto& target : targets) origins[target.service] = target.origin;
    // Wait for upstream services before testing routes through a gateway.
    for (std::size_t i = 0; i < options.services.size(); ++i) {
        auto& service = options.services[i];
        labelled.push_back(!service.readiness.path.empty());
        if (!labelled.back()) {
            std::cout << "Waiting for HTTP on " << service.name << ":" << service.port << std::endl;
            service.readiness.path = HttpClient::discover_path(origins[i], service.name, interrupted,
                                                               options.readiness_timeout);
            if (interrupted) return;
        }
    }

    std::map<std::filesystem::path, RouteCandidates> cache;
    std::vector<ServiceConfig> selected;
    std::vector<std::size_t> indices(options.services.size(), options.services.size());
    std::vector<unsigned> counts;
    for (std::size_t i = 0; i < options.services.size(); ++i) {
        auto& service = options.services[i];
        RouteCandidates valid;
        if (labelled[i]) {
            valid.emplace(service.readiness.path, "(Compose label)");
        } else {
            const auto paths = candidates(origins[i], definitions.at(service.name), file, cache, interrupted);
            int attempts = 0;
            for (const auto& [path, pattern] : paths) {
                if (interrupted) return;
                if (++attempts > 24 || valid.size() >= 8) break;
                if (HttpClient::probe_get(origins[i], path)) valid.emplace(path, pattern);
            }
            if (valid.empty() && !interrupted &&
                (service.readiness.path == "/" || HttpClient::probe_get(origins[i], "/"))) {
                std::cout << "Warning: " << service.name << " has no verified API routes. Testing the homepage only.\n";
                valid.emplace("/", "/");
            }
        }
        if (valid.empty()) {
            std::cout << "Warning: " << service.name << " has no verified public application GET. "
                      << "Monitoring only. Set scalebench.path or use --config.\n";
            continue;
        }
        if (service.readiness.path.empty()) service.readiness.path = valid.begin()->first;
        indices[i] = selected.size();
        service.readiness.service = selected.size();
        for (const auto& [path, pattern] : valid) {
            Endpoint endpoint{path};
            endpoint.service = selected.size();
            options.traffic.endpoints.push_back(std::move(endpoint));
            options.route_templates.push_back(pattern);
        }
        counts.push_back(static_cast<unsigned>(valid.size()));
        selected.push_back(service);
    }
    if (interrupted) return;
    if (selected.empty())
        throw std::invalid_argument("No verified public GET routes for load. Set scalebench.path or use --config.");
    std::erase_if(targets, [&](const auto& t) { return indices[t.service] == options.services.size(); });
    for (auto& target : targets) target.service = indices[target.service];
    options.services = std::move(selected);
    // 840 is divisible by all possible per-service route counts (1..8).
    for (const auto count : counts)
        options.traffic.weights.insert(options.traffic.weights.end(), count, 840 / count);
}
}

std::string find_compose_file(const std::string& directory) {
    for (auto file : {"compose.yaml", "compose.yml", "docker-compose.yaml", "docker-compose.yml"}) {
        if (std::filesystem::is_regular_file(std::filesystem::path(directory) / file)) {
            std::cout << "Using " << file << '\n';
            return file;
        }
    }
    throw std::invalid_argument("No Compose file found. Run in the application folder or pass --compose FILE.");
}

ComposeProject::ComposeProject(std::string file) : file_(std::move(file)) {
    std::random_device random;
    project_ = "scalebench-" + std::to_string(random()) + "-" + std::to_string(random());
}

std::vector<std::string> ComposeProject::command(std::initializer_list<std::string> args) const {
    std::vector<std::string> cmd{"docker"};
    if (quiet_) cmd.insert(cmd.end(), {"--log-level", "error"});
    cmd.push_back("compose");
    if (quiet_) cmd.insert(cmd.end(), {"--progress", "quiet"});
    cmd.insert(cmd.end(), {"-p", project_, "-f", file_});
    cmd.insert(cmd.end(), args);
    return cmd;
}

std::vector<HttpTarget> ComposeProject::start(Options& options,
                                              const volatile std::sig_atomic_t& interrupted,
                                              const ComposeRevision& revision) {
    Routes routes;
    try {
        const auto config = Json::parse(command_text(command({"config", "--format", "json"})));
        // Keep initial configuration warnings, avoid repeating them on every poll.
        quiet_ = options.discover_http;
        const bool initial = options.discover_http && options.services.empty();
        if (initial) options.services = infer_services(config.at("services"));
        const bool isolate = !revision.root.empty() || options.discover_http;
        const auto yaml = make_override(config, options.services, routes, revision, project_, isolate);
        const auto merged = Json::parse(command_text(command({"-f", "-", "config", "--format", "json"}),
                                                     override_input(yaml).get()));
        check_bindings(merged.at("services"), routes);
        // Compose --wait can abort as soon as a worker exits, even when Docker
        // is about to restart it. For these projects wait on the whole stack below.
        const bool watch_restarts = std::ranges::any_of(config.at("services"), [](const Json& service) {
            return service.value("restart", "no") != "no" ||
                   (service.contains("deploy") && service.at("deploy").contains("restart_policy"));
        });
        auto up = command({"-f", "-", "up", "--detach"});
        if (!watch_restarts)
            up.insert(up.end(), {"--wait", "--wait-timeout", std::to_string(options.readiness_timeout)});
        if (isolate) {
            check_isolation(merged, project_, revision);
            comparison_override_ = yaml;
            up.push_back("--build");
        }
        if (interrupted) return {};
        std::cout << "Compose project " << project_ << std::endl;
        started_ = true; // Even a failed up can leave a network and some containers.
        if (quiet_) std::cout << "Starting isolated Compose stack..." << std::endl;
        // A dependency can exit before Compose starts its dependants. Only
        // retry failed startup, never builds or a trial that has sent traffic.
        for (int attempt = 0; ; ++attempt) {
            try {
                run_command(up, override_input(yaml).get(), nullptr, &interrupted);
                break;
            } catch (const std::runtime_error&) {
                if (interrupted) return {};
                if (!options.discover_http) throw;
                const auto failed = container_list(command_text(command({"ps", "--all", "--format", "json"})));
                std::string service;
                for (const auto& row : failed) {
                    const auto name = row.at("Service").get<std::string>();
                    if (row.at("State") != "exited" || row.value("ExitCode", 0) == 0) continue;
                    for (const auto& other : config.at("services")) {
                        if (!other.contains("depends_on") || !other.at("depends_on").contains(name)) continue;
                        const auto& dependency = other.at("depends_on").at(name);
                        if (dependency.value("condition", "") != "service_completed_successfully")
                            service = name;
                    }
                }
                if (service.empty())
                    throw std::runtime_error("Compose startup failed. Check the Docker error above and the required app environment.");
                if (attempt == 2)
                    throw std::runtime_error("Compose dependency " + service + " exited after 3 startup attempts");
                std::cout << "Retrying Compose startup after " << service << " exited ("
                          << attempt + 1 << "/2)" << std::endl;
                std::this_thread::sleep_for(std::chrono::seconds(2));
                if (interrupted) return {};
                std::erase(up, "--build");
                if (!attempt) up.insert(up.end(), {"--no-build", "--no-recreate"});
            }
        }
        if (interrupted) return {};
        // A restart policy may hide a failing worker behind an initially healthy stack.
        // Allow Docker to recover it, without rebuilding or replaying the workload.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(options.readiness_timeout);
        Json rows;
        std::string previous_start, last_waiting;
        auto stable_since = std::chrono::steady_clock::now();
        const auto settle = std::chrono::seconds(std::min(3, options.readiness_timeout / 2));
        while (!interrupted) {
            rows = container_list(command_text(command({"ps", "--all", "--format", "json"})));
            if (!watch_restarts) break;
            std::string waiting;
            std::vector<std::string> running;
            for (const auto& row : rows) {
                const auto state = row.at("State").get<std::string>();
                if (state == "exited" && row.value("ExitCode", -1) == 0) continue;
                running.push_back(row.at("Name").get<std::string>());
                const auto health = row.value("Health", "");
                if (state != "running" || (!health.empty() && health != "healthy")) {
                    waiting = row.at("Service").get<std::string>() + " (" +
                              (state == "running" ? health : state) + ")";
                    break;
                }
            }
            if (waiting.empty() && !running.empty()) {
                // A worker can briefly be running at every poll while crashing
                // between them. Require unchanged start times, not just status.
                std::ranges::sort(running);
                std::vector<std::string> inspect{"docker", "inspect", "--type", "container", "--format",
                    "{{.Id}} {{.State.StartedAt}} {{.RestartCount}} {{.State.Status}}"};
                inspect.insert(inspect.end(), running.begin(), running.end());
                const auto starts = command_text(std::move(inspect));
                const auto now = std::chrono::steady_clock::now();
                if (starts != previous_start) stable_since = now;
                previous_start = starts;
                if (now - stable_since >= settle && starts.find(" restarting") == starts.npos) break;
            } else {
                previous_start.clear();
                if (last_waiting != waiting) std::cout << "Waiting for " << waiting << std::endl;
                last_waiting = waiting;
            }
            if (std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error("Compose startup timeout waiting for " +
                                         (waiting.empty() ? "stable containers" : waiting) +
                                         ". Check the service or increase --readiness-timeout.");
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (interrupted) return {};
        auto targets = discover(rows, routes, containers_);
        if (options.discover_http) {
            // Freeze the verified baseline workload across revisions and rounds.
            if (initial) choose_routes(options, targets, merged.at("services"), file_, interrupted);
            if (interrupted) return {};
            for (const auto& service : options.services)
                std::cout << "Readiness GET " << service.name << ":" << service.port << service.readiness.path << '\n';
            for (const auto& endpoint : options.traffic.endpoints) {
                const auto& service = options.services.at(endpoint.service);
                std::cout << "Auto GET " << service.name << ":" << service.port << endpoint.path << '\n';
            }
            std::cout << "Equal shares across selected services, then across their routes.\n";
        }
        return targets;
    } catch (const Json::exception&) {
        // A parser diagnostic can include values from the resolved environment.
        throw std::runtime_error("Unexpected Docker Compose JSON output");
    }
}

void ComposeProject::stop() {
    if (!started_) return;
    if (comparison_override_.empty()) run_command(command({"down"}));
    else run_command(command({"-f", "-", "down", "--volumes", "--rmi", "local"}),
                     override_input(comparison_override_).get());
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
