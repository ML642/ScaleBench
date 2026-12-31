#include "RouteDiscovery.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <vector>

namespace scalebench {
namespace {
using Json = nlohmann::json;
using Params = std::map<std::string, std::string>;
namespace fs = std::filesystem;

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool public_read(const std::string& path) {
    if (path.size() < 2 || path.size() > 256 || path.front() != '/' ||
        path.find("//") != path.npos || path.find("..") != path.npos ||
        path.find_first_not_of("/abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.:{}") != path.npos)
        return false;
    const auto key = lower(path);
    for (auto part : {"health", "ready", "readiness", "liveness", "metrics", "actuator", "swagger",
                      "openapi", "oauth", "auth/", "login", "logout", "signout", "register", "password",
                      "token", "session", "delete", "remove", "reset", "restart", "shutdown", "admin",
                      "callback", "webhook", "trigger", "execute", "unsubscribe", "confirm", "activate",
                      "payment", "checkout", "create", "update", "refresh", "send", "export", "debug"})
        if (key.find(part) != key.npos) return false;
    return !key.ends_with("/test") && !key.ends_with("/ping") && !key.ends_with("/status") &&
           !key.ends_with("/docs") && !key.ends_with("/auth");
}

bool argument(const std::string& name) {
    if (name.empty() || name.size() > 64 ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != name.npos)
        return false;
    const auto key = lower(name);
    for (auto word : {"key", "secret", "auth", "password", "token", "session", "url", "redirect", "callback"})
        if (key.find(word) != key.npos) return false;
    return true;
}

std::string sample(const std::string& name, const Json& schema = Json::object()) {
    const auto key = lower(name);
    const auto format = schema.value("format", "");
    if (format == "uuid" || key == "uuid") return "00000000-0000-4000-8000-000000000001";
    if (format == "date-time") return "2030-01-15T18:00:00Z";
    if (format == "date" || key.ends_with("date")) return "2030-01-15";
    if (format == "time" || key.ends_with("time")) return "18:00";
    if (schema.value("type", "") == "boolean") return "false";
    if (schema.contains("minimum") && schema.at("minimum").is_number_integer() && schema.at("minimum") > 1)
        return schema.at("minimum").dump();
    if (key == "limit" || key == "size") return "10";
    if (key == "q" || key == "query" || key == "search") return "sample";
    return "1";
}

void add(RouteCandidates& routes, const std::string& path, const Params& params, const Params& query) {
    if (!public_read(path) || routes.size() >= 64 || query.size() > 12) return;
    std::string url;
    std::istringstream segments(path.substr(1));
    for (std::string segment; std::getline(segments, segment, '/'); ) {
        url += '/';
        if (segment.starts_with(':') || (segment.starts_with('{') && segment.ends_with('}'))) {
            const auto key = segment.substr(1, segment.size() - (segment.starts_with(':') ? 1 : 2));
            if (!argument(key)) return;
            url += params.contains(key) ? params.at(key) : sample(key);
        } else {
            if (segment.find_first_of("{}:") != segment.npos || segment == ".") return;
            url += segment;
        }
    }
    if (path.ends_with('/')) url += '/';
    char separator = '?';
    for (const auto& [key, value] : query) {
        if (!argument(key)) return;
        url += separator + key + '=' + value;
        separator = '&';
    }
    routes.emplace(url, path);
}

std::string example(const Json& param) {
    const auto schema = param.contains("schema") ? param.at("schema") : param;
    if (schema.contains("$ref") || schema.value("type", "") == "object" || schema.value("type", "") == "array")
        return {};
    Json value;
    if (param.contains("example")) value = param.at("example");
    else if (schema.contains("example")) value = schema.at("example");
    else if (schema.contains("default")) value = schema.at("default");
    else if (schema.contains("enum") && !schema.at("enum").empty()) value = schema.at("enum").at(0);
    if (value.is_number_integer() || value.is_boolean()) return value.dump();
    if (value.is_string()) {
        auto s = value.get<std::string>();
        if (s.size() <= 64 && s != "." && s.find("..") == s.npos &&
            s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") == s.npos)
            return s;
    }
    return sample(param.at("name").get<std::string>(), schema);
}

void operation(const Json& doc, const std::string& path, const Json& item, RouteCandidates& result) {
    if (!item.contains("get") || !item.at("get").is_object()) return;
    const auto& get = item.at("get");
    const auto& policy = get.contains("security") ? get : doc;
    if ((policy.contains("security") && !policy.at("security").empty()) ||
        get.contains("requestBody") || get.value("deprecated", false)) return;
    Params args, query;
    for (const auto* level : {&item, &get}) {
        if (!level->contains("parameters")) continue;
        for (const auto& p : level->at("parameters")) {
            if (p.contains("$ref")) return;
            const auto location = p.at("in").get<std::string>();
            const auto name = p.at("name").get<std::string>();
            if (location != "path" && !p.value("required", false)) continue;
            if (!argument(name) || (location != "query" && location != "path")) return;
            auto value = example(p);
            if (value.empty()) return;
            (location == "path" ? args : query)[name] = value;
        }
    }
    auto base = doc.value("basePath", "");
    if (base.ends_with('/')) base.pop_back();
    add(result, base + path, args, query);
}

// Recognize literal Express/FastAPI declarations. No application code is executed.
RouteCandidates declarations(const std::vector<std::string>& files) {
    static const std::regex mount(R"rx(\b\w+\.use\(\s*['"](/[^'"]*)['"]\s*,\s*(\w+))rx");
    static const std::regex factory(R"rx(\bcreate(\w+Routes)\b)rx");
    static const std::regex get(R"rx(\b(\w+)\.get\(\s*['"](/[^'"]*)['"]\s*(?:,\s*(?:\w+\.)?(\w+))?)rx");
    static const std::regex method(R"rx(^\s*(\w+)\s*:\s*async\b)rx");
    static const std::regex query(R"rx(\b(?:req|request)\.query\.(\w+))rx");
    std::map<std::string, std::string> mounts;
    std::map<std::string, Params> parameters;
    struct Declaration { std::string router, path, handler; };
    std::vector<Declaration> reads;
    for (const auto& source : files) {
        std::istringstream input(source);
        std::string router, handler;
        bool guarded = false;
        for (std::string line; std::getline(input, line); ) {
            if (line.size() > 1024) continue;
            const auto start = line.find_first_not_of(" \t");
            if (start == line.npos || line.compare(start, 2, "//") == 0 || line[start] == '#') continue;
            std::smatch m;
            if (std::regex_search(line, m, mount)) mounts[lower(m[2])] = m[1];
            if (std::regex_search(line, m, factory)) router = lower(m[1]);
            if (line.find("= Router(") != line.npos) guarded = false;
            if (line.find("router.use(") != line.npos && lower(line).find("auth") != line.npos) guarded = true;
            if (std::regex_search(line, m, method)) handler = m[1];
            if (!handler.empty() && line.find(".query.") != line.npos) {
                for (std::sregex_iterator it(line.begin(), line.end(), query), end; it != end; ++it) {
                    const auto name = (*it)[1].str();
                    parameters[handler][name] = sample(name);
                }
            }
            if (!guarded && line.find(".get(") != line.npos && std::regex_search(line, m, get) &&
                lower(line).find("auth") == line.npos) {
                reads.push_back({m[1] == "router" ? router : lower(m[1]), m[2], m[3]});
            }
        }
    }
    RouteCandidates result;
    for (const auto& read : reads) {
        const auto prefix = mounts.find(read.router);
        const auto path = prefix == mounts.end() ? read.path : prefix->second + read.path;
        add(result, path, {}, parameters[read.handler]);
    }
    return result;
}
}

std::optional<RouteCandidates> openapi_routes(const std::string& document) {
    if (document.size() > 1024 * 1024) return std::nullopt;
    const auto doc = Json::parse(document, nullptr, false);
    if ((!doc.contains("openapi") && !doc.contains("swagger")) ||
        !doc.contains("paths") || !doc.at("paths").is_object()) return std::nullopt;
    RouteCandidates result;
    for (const auto& [path, item] : doc.at("paths").items()) {
        try { operation(doc, path, item, result); }
        catch (const Json::exception&) { /* Skip malformed operations individually. */ }
    }
    return result;
}

RouteCandidates source_routes(const fs::path& context) {
    std::vector<std::string> files;
    std::error_code error;
    const std::set<std::string> excluded{"node_modules", "vendor", "build", "dist", "coverage", "tests", "__tests__"};
    std::size_t total = 0, visited = 0;
    fs::recursive_directory_iterator it(context, fs::directory_options::skip_permission_denied, error), end;
    for (; !error && it != end && ++visited <= 4096; it.increment(error)) {
        const auto& path = it->path();
        const auto name = path.filename().string();
        if (it->is_symlink(error) || name.starts_with('.') || excluded.contains(name) || it.depth() > 8) {
            it.disable_recursion_pending();
            continue;
        }
        const bool spec = name == "openapi.json" || name == "swagger.json";
        if (!spec && path.extension() != ".js" && path.extension() != ".ts" && path.extension() != ".py") continue;
        if (name.find(".test.") != name.npos || name.find(".spec.") != name.npos || !it->is_regular_file(error)) continue;
        const auto size = it->file_size(error);
        if (error || size > 1024 * 1024 || total + size > 4 * 1024 * 1024) continue;
        total += size;
        std::ifstream input(path);
        if (!input) continue;
        std::string content((std::istreambuf_iterator<char>(input)), {});
        if (spec) {
            if (auto routes = openapi_routes(content)) return *routes;
        } else files.push_back(std::move(content));
    }
    return declarations(files);
}

}
