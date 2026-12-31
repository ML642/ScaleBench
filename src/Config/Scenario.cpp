#include "Scenario.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string_view>

namespace scalebench {
namespace {
using Json = nlohmann::json;

void fields(const Json& object, std::initializer_list<std::string_view> allowed) {
    if (!object.is_object()) throw std::invalid_argument("Expected a JSON object");
    for (const auto& [key, value] : object.items())
        if (std::ranges::find(allowed, key) == allowed.end())
            throw std::invalid_argument("Unknown scenario field: " + key);
}

int integer(const Json& object, const char* key, int low, int high) {
    if (!object.contains(key) || !object[key].is_number_integer() ||
        object[key] < low || object[key] > high)
        throw std::invalid_argument(std::string(key) + " must be an integer in " +
                                    std::to_string(low) + ".." + std::to_string(high));
    return object[key].get<int>();
}

std::string text(const Json& value) {
    if (!value.is_string()) throw std::invalid_argument("Expected a string");
    auto s = value.get<std::string>();
    if (std::ranges::any_of(s, [](unsigned char ch) { return std::iscntrl(ch); }))
        throw std::invalid_argument("Unexpected control character");
    return s;
}

std::string path(const Json& value) {
    auto s = text(value);
    if (!s.starts_with('/') || s.find_first_of(" #") != s.npos)
        throw std::invalid_argument("Expected a path starting with /");
    return s;
}

Endpoint endpoint(const Json& item) {
    fields(item, {"path", "method", "weight", "headers", "body"});
    if (!item.contains("path")) throw std::invalid_argument("Missing path");
    Endpoint ep{path(item["path"])};
    if (item.contains("method")) ep.method = text(item["method"]);
    if (ep.method != "GET" && ep.method != "POST" && ep.method != "PUT" &&
        ep.method != "PATCH" && ep.method != "DELETE")
        throw std::invalid_argument("Expected GET, POST, PUT, PATCH or DELETE");

    std::set<std::string> names;
    if (item.contains("headers")) {
        const auto& headers = item["headers"];
        if (!headers.is_object()) throw std::invalid_argument("headers must be an object");
        for (const auto& [name, value] : headers.items()) {
            if (name.empty() || !std::ranges::all_of(name, [](unsigned char c) {
                    return std::isalnum(c) || std::string_view("!#$%&'*+-.^_`|~").find(c) != std::string_view::npos;
                })) throw std::invalid_argument("Invalid header name");
            auto lower = name;
            for (char& c : lower) c = std::tolower(static_cast<unsigned char>(c));
            if (!names.insert(lower).second) throw std::invalid_argument("Duplicate header");
            if (lower == "content-length" || lower == "transfer-encoding")
                throw std::invalid_argument("libcurl manages request framing");
            const auto v = text(value);
            ep.headers.push_back(name + (v.empty() ? ";" : ": " + v));
        }
    }
    if (item.contains("body")) {
        if (ep.method == "GET") throw std::invalid_argument("GET does not accept a body");
        const auto& body = item["body"];
        ep.body = body.is_string() ? body.get<std::string>() : body.dump();
        if (!names.contains("content-type"))
            ep.headers.push_back(body.is_string() ? "Content-Type: text/plain" : "Content-Type: application/json");
    }
    return ep;
}
Endpoint parse_endpoints(const Json& config, Traffic& traffic, std::size_t service) {
    if (!config.contains("endpoints") || !config["endpoints"].is_array() || config["endpoints"].empty())
        throw std::invalid_argument("Expected a non-empty endpoints array");

    const auto first = traffic.endpoints.size();
    for (const auto& item : config["endpoints"]) {
        try {
            traffic.endpoints.push_back(endpoint(item));
            traffic.endpoints.back().service = service;
            traffic.weights.push_back(item.contains("weight") ? integer(item, "weight", 1, 1000) : 1);
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument("endpoints[" + std::to_string(traffic.weights.size() - first) + "]: " + e.what());
        }
    }
    if (config.contains("readiness_path")) return Endpoint{path(config["readiness_path"])};
    for (auto i = first; i < traffic.endpoints.size(); ++i)
        if (traffic.endpoints[i].method == "GET") return traffic.endpoints[i];
    throw std::invalid_argument("Set readiness_path for targets without a GET endpoint");
}

void parse_services(const Json& services, Traffic& traffic, Options& options) {
    const bool compose = options.uses_compose();
    if (options.mode != Mode::Run && options.mode != Mode::Capacity && !(options.mode == Mode::Compare && compose))
        throw std::invalid_argument("Multiple services require run, capacity or compare --compose");
    if (!services.is_array() || services.empty() || services.size() > 16)
        throw std::invalid_argument("Expected 1..16 entries in services");
    std::set<std::string> names;
    for (const auto& item : services) {
        try {
            fields(item, {"name", "image", "port", "endpoints", "readiness_path"});
            if (!item.contains("name")) throw std::invalid_argument("Each service needs a name");
            auto name = text(item["name"]);
            if (name.empty() || !names.insert(name).second)
                throw std::invalid_argument("Expected a unique service name");
            std::string image;
            if (compose) {
                if (item.contains("image"))
                    throw std::invalid_argument("Set images in the Compose file only");
                if (!std::isalnum(static_cast<unsigned char>(name.front())) ||
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") != name.npos)
                    throw std::invalid_argument("Invalid Compose service name");
            } else {
                if (name.size() > 63 || name.front() == '-' || name.back() == '-' ||
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != name.npos)
                    throw std::invalid_argument("Expected a lowercase DNS label");
                if (!item.contains("image")) throw std::invalid_argument("Missing service image");
                image = text(item["image"]);
                if (image.empty() || image.front() == '-' || image.find(' ') != image.npos)
                    throw std::invalid_argument("Invalid service image");
            }
            int port = item.contains("port") ? integer(item, "port", 1, 65535) : (compose ? 0 : 80);
            auto probe = parse_endpoints(item, traffic, options.services.size());
            options.services.push_back({name, image, port, std::move(probe)});
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument("services[" + std::to_string(options.services.size()) + "]: " + e.what());
        }
    }
}

}

void parse_scenario(std::istream& input, Options& options) {
    Json config;
    try {
        config = Json::parse(input);
    } catch (const Json::parse_error& e) {
        throw std::invalid_argument("Invalid JSON at byte " + std::to_string(e.byte));
    }
    Traffic traffic;
    if (config.contains("services")) {
        fields(config, {"services", "stages", "rps", "duration"});
        parse_services(config["services"], traffic, options);
    } else {
        if (options.uses_compose())
            throw std::invalid_argument("--compose requires a scenario with a services array");
        fields(config, {"image", "port", "endpoints", "readiness_path", "stages", "rps", "duration"});
        if (config.contains("image")) options.image = text(config["image"]);
        if (config.contains("port")) options.port = integer(config, "port", 1, 65535);
        traffic.readiness = parse_endpoints(config, traffic, 0);
    }

    if (config.contains("stages")) {
        if (config.contains("rps") || config.contains("duration"))
            throw std::invalid_argument("Use stages without rps or duration");
        const auto& stages = config["stages"];
        if (!stages.is_array() || stages.empty()) throw std::invalid_argument("Expected a non-empty stages array");
        for (const auto& stage : stages) {
            fields(stage, {"rps", "duration"});
            traffic.stages.push_back({integer(stage, "rps", 0, 1000), integer(stage, "duration", 1, 300)});
            if (traffic.duration() > 300) throw std::invalid_argument("Total stage duration exceeds 300 seconds");
        }
    } else {
        traffic.stages.push_back({config.contains("rps") ? integer(config, "rps", 1, 1000) : 10,
                                  config.contains("duration") ? integer(config, "duration", 1, 300) : 5});
    }
    options.traffic = std::move(traffic);
}

void load_scenario(const std::string& path, Options& options) {
    std::ifstream input(path);
    if (!input) throw std::invalid_argument("Cannot open scenario: " + path);
    parse_scenario(input, options);
}
}
