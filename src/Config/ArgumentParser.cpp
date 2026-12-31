#include "ArgumentParser.hpp"
#include "Scenario.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string_view>

namespace scalebench {
namespace {
int number(std::string_view value, int limit) {
    int result = 0;
    auto end = value.data() + value.size();
    auto [ptr, error] = std::from_chars(value.data(), end, result);
    if (error != std::errc{} || ptr != end || result < 1 || result > limit)
        throw std::invalid_argument("Expected an integer in 1.." + std::to_string(limit));
    return result;
}

void split_list(std::string_view value, auto append) {
    while (true) {
        auto comma = value.find(',');
        auto item = value.substr(0, comma);
        if (item.empty()) throw std::invalid_argument("Empty list entry");
        append(item);
        if (comma == value.npos) return;
        value.remove_prefix(comma + 1);
    }
}
}

Options parse_arguments(int argc, char** argv) {
    Options opts;

    if (argc == 1) {
        opts.mode = Mode::Simulate;
        return opts;
    }

    if (std::string_view(argv[1]) == "simulate") {
        if (argc != 2) {
            throw std::invalid_argument(
                "simulate does not accept additional arguments"
            );
        }
        opts.mode = Mode::Simulate;
        return opts;
    }

    int first_flag = 2;
    const std::string_view command = argv[1];
    if (command == "import") {
        if (argc < 4 || std::string_view(argv[2]) != "nginx")
            throw std::invalid_argument("Expected import nginx FILE");
        opts.mode = Mode::Import;
        auto& settings = opts.import_settings;
        settings.file = argv[3];
        for (int i = 4; i < argc; ++i) {
            std::string_view flag = argv[i];
            if (flag == "--include-writes") settings.include_writes = true;
            else if (flag == "--port" && i + 1 < argc) settings.port = number(argv[++i], 65535);
            else if (flag == "--readiness-path" && i + 1 < argc && *argv[i+1])
                settings.readiness_path = argv[++i];
            else throw std::invalid_argument("Invalid import option or missing value");
        }
        return opts;
    }
    if (command == "compare") {
        if (argc < 4 || !*argv[2] || !*argv[3] || *argv[2] == '-' || *argv[3] == '-')
            throw std::invalid_argument("Expected compare BASE CANDIDATE");
        opts.mode = Mode::Compare;
        opts.rounds = 1;
        opts.baseline = argv[2];
        opts.candidate = argv[3];
        first_flag = 4;
    } else if (command == "capacity") {
        opts.mode = Mode::Capacity;
        opts.concurrency = 128;
    } else if (command == "optimize") {
        opts.mode = Mode::Optimize;
    } else if (command != "run") {
        throw std::invalid_argument("Unknown command (see --help)");
    }


    auto& traffic = opts.traffic;
    Stage constant{10, 5};
    bool fixed_rate = false;
    bool traffic_flags = false;
    bool rounds_set = false;
    bool concurrency_set = false;
    bool timeout_set = false;
    bool port_set = false;
    std::string config;
    std::string image;
    for (int i = first_flag; i < argc; ++i) {
        std::string_view flag = argv[i];
        if (flag == "--monitor") {
            if (opts.monitor) throw std::invalid_argument("Duplicate --monitor");
            opts.monitor = true;
            continue;
        }
        if (flag == "--compose") {
            if (opts.mode == Mode::Optimize || opts.uses_compose())
                throw std::invalid_argument("Expected one --compose [FILE] with run, capacity or compare");
            if (i + 1 == argc || std::string_view(argv[i + 1]).starts_with("--")) opts.find_compose = true;
            else {
                opts.compose_file = argv[++i];
                if (opts.compose_file.empty() || opts.compose_file.front() == '-')
                    throw std::invalid_argument("Expected a Compose filename");
            }
            continue;
        }
        if (++i == argc) throw std::invalid_argument("Missing option value for " + std::string(flag));
        std::string_view value = argv[i];
        if (opts.mode == Mode::Capacity) {
            auto& search = opts.capacity;
            if (flag == "--start-rps") { search.start = number(value, 1000); continue; }
            if (flag == "--max-rps") { search.maximum = number(value, 1000); continue; }
            if (flag == "--precision") { search.precision = number(value, 1000); continue; }
            if (flag == "--duration") { search.seconds = number(value, 300); continue; }
            if (flag == "--p95-ms") { search.p95_ms = number(value, 60000); continue; }
            if (flag == "--max-error-rate") {
                const auto end = value.data() + value.size();
                auto [ptr, error] = std::from_chars(value.data(), end, search.max_error_percent);
                if (error != std::errc{} || ptr != end || !std::isfinite(search.max_error_percent) ||
                    search.max_error_percent < 0 || search.max_error_percent > 100)
                    throw std::invalid_argument("Expected --max-error-rate in 0..100 percent");
                continue;
            }
            if (flag == "--rps" || flag == "--stages")
                throw std::invalid_argument("Use --start-rps and --max-rps with capacity");
        }
        if (opts.mode == Mode::Compare && (flag == "--fail-on-p95-regression" ||
            flag == "--fail-on-p99-regression" || flag == "--fail-on-throughput-regression")) {
            auto& limit = flag == "--fail-on-p95-regression" ? opts.p95_regression :
                          flag == "--fail-on-p99-regression" ? opts.p99_regression : opts.throughput_regression;
            double percent = 0;
            const auto end = value.data() + value.size();
            auto [ptr, error] = std::from_chars(value.data(), end, percent);
            if (limit || error != std::errc{} || ptr != end || !std::isfinite(percent) || percent < 0 ||
                (flag == "--fail-on-throughput-regression" && percent > 100))
                throw std::invalid_argument("Expected one valid percentage for " + std::string(flag));
            limit = percent;
            continue;
        }
        if (flag == "--config") {
            if (!config.empty() || value.empty()) throw std::invalid_argument("Expected one config file");
            config = value;
            continue;
        }
        if (flag == "--concurrency") {
            if (concurrency_set) throw std::invalid_argument("Expected one --concurrency value");
            opts.concurrency = number(value, 4096);
            concurrency_set = true;
            continue;
        }
        if (flag == "--readiness-timeout") {
            if (timeout_set) throw std::invalid_argument("Expected one --readiness-timeout value");
            opts.readiness_timeout = number(value, 600);
            timeout_set = true;
            continue;
        }
        if (flag == "--service" && opts.mode == Mode::Compare) {
            if (!opts.compose_service.empty() || value.empty() || value.starts_with('-'))
                throw std::invalid_argument("Expected one --service NAME");
            opts.compose_service = value;
            continue;
        }
        if ((flag == "--report" || flag == "--project") && opts.mode == Mode::Compare) {
            auto& field = flag == "--report" ? opts.report : opts.project;
            if (!field.empty() || value.empty() || value.starts_with('-'))
                throw std::invalid_argument("Expected one value for " + std::string(flag));
            field = value;
            continue;
        }
        if (flag == "--port" || flag == "--endpoint" || flag == "--endpoint-weights" ||
            flag == "--stages" || flag == "--rps" || flag == "--duration") traffic_flags = true;
        if (flag == "--image" && opts.mode != Mode::Compare) {
            if (value.empty()) throw std::invalid_argument("Expected --image IMAGE");
            image = value;
        }
        else if (flag == "--repo" && opts.mode == Mode::Compare) opts.repo = value;
        else if (flag == "--replicas" && opts.mode == Mode::Optimize) {
            opts.replicas = number(value, 16);
            if (opts.replicas < 2) throw std::invalid_argument("Expected 2..16 replicas");
        } else if (flag == "--weights" && opts.mode == Mode::Optimize) {
            split_list(value, [&](auto weight) { opts.weights.push_back(number(weight, 1000)); });
        } else if (flag == "--strategies" && opts.mode == Mode::Optimize) {
            split_list(value, [&](auto name) { opts.strategies.emplace_back(name); });
        } else if (flag == "--rounds" && (opts.mode == Mode::Optimize || opts.mode == Mode::Compare)) {
            if (rounds_set) throw std::invalid_argument("Expected one --rounds value");
            opts.rounds = number(value, 9);
            rounds_set = true;
        }
        else if (flag == "--port") { opts.port = number(value, 65535); port_set = true; }
        else if (flag == "--endpoint") {
            if (!value.starts_with('/') || value.find_first_of(" \t\r\n#") != value.npos)
                throw std::invalid_argument("Expected a path starting with /");
            if (std::ranges::find(traffic.endpoints, value, &Endpoint::path) != traffic.endpoints.end())
                throw std::invalid_argument("Duplicate endpoint. Use --endpoint-weights instead");
            traffic.endpoints.push_back({std::string(value)});
        } else if (flag == "--endpoint-weights") {
            split_list(value, [&](auto weight) { traffic.weights.push_back(number(weight, 1000)); });
        } else if (flag == "--stages") {
            split_list(value, [&](std::string_view item) {
                const auto colon = item.find(':');
                if (colon == item.npos) throw std::invalid_argument("Expected --stages RPS:SECONDS,...");
                const auto rate = item.substr(0, colon);
                traffic.stages.push_back({rate == "0" ? 0 : number(rate, 1000),
                                          number(item.substr(colon + 1), 300)});
                if (traffic.duration() > 300)
                    throw std::invalid_argument("Total stage duration exceeds 300 seconds");
            });
        } else if (flag == "--rps" || flag == "--duration") {
            fixed_rate = true;
            if (flag == "--rps") constant.rps = number(value, 1000);
            else constant.seconds = number(value, 300);
        }
        else throw std::invalid_argument("Unknown option: " + std::string(flag));
    }
    if ((opts.mode == Mode::Run || opts.mode == Mode::Capacity) && !opts.uses_compose() && image.empty() && config.empty())
        opts.find_compose = true;
    if (opts.uses_compose()) {
        if (!image.empty()) throw std::invalid_argument("Omit --image with Compose");
        if (!timeout_set) opts.readiness_timeout = 90;
        opts.discover_http = config.empty();
        if (opts.discover_http) {
            if (port_set || !traffic.endpoints.empty() || !traffic.weights.empty())
                throw std::invalid_argument("Use --config for per-service paths, weights and ports with Compose");
            opts.monitor = true;
            if (opts.mode != Mode::Capacity && traffic.stages.empty() && !fixed_rate)
                traffic.stages = {{10, 5}, {50, 5}, {100, 5}, {200, 5}};
        }
    }
    if (opts.mode == Mode::Compare) {
        if (!opts.project.empty() && opts.report.empty())
            throw std::invalid_argument("Use --project NAME with --report FILE");
        if (!opts.report.empty()) {
            namespace fs = std::filesystem;
            auto overwrites = [&](const fs::path& input) {
                if (input.empty()) return false;
                std::error_code error;
                return fs::path(opts.report).lexically_normal() == input.lexically_normal() ||
                       fs::equivalent(opts.report, input, error);
            };
            if (opts.find_compose) {
                for (auto file : {"compose.yaml", "compose.yml", "docker-compose.yaml", "docker-compose.yml"})
                    if (overwrites(fs::path(opts.compose_service.empty() ? opts.repo : ".") / file))
                        throw std::invalid_argument("Choose a separate output file for --report");
            }
            if (overwrites(config) || overwrites(opts.compose_file) ||
                (!opts.compose_file.empty() && opts.compose_service.empty() &&
                 overwrites(fs::path(opts.repo) / opts.compose_file)))
                throw std::invalid_argument("Choose a separate output file for --report");
        }
        if (!opts.uses_compose() && (!opts.compose_service.empty() || rounds_set))
            throw std::invalid_argument("compare requires --compose for --service or --rounds");
        if (!opts.compose_file.empty() && opts.compose_service.empty()) {
            const std::filesystem::path path(opts.compose_file);
            if (path.is_absolute() || std::ranges::find(path, "..") != path.end())
                throw std::invalid_argument("Use a repository-relative Compose path or --service NAME for a fixed stack");
        }
    }
    if (!config.empty()) {
        if (traffic_flags)
            throw std::invalid_argument("--config replaces --port, --endpoint, --endpoint-weights, --rps, --duration and --stages");
        load_scenario(config, opts);
    } else if (!opts.discover_http) {
        if (traffic.endpoints.empty()) traffic.endpoints.push_back({"/"});
        traffic.readiness = traffic.endpoints.front();
    }
    if (!opts.services.empty() && !image.empty())
        throw std::invalid_argument("Set images in services and omit --image");
    if (!image.empty()) opts.image = image;
    if (!opts.uses_compose() && opts.services.empty() && opts.mode != Mode::Compare && (opts.image.empty() || opts.image.front() == '-' ||
        opts.image.find_first_of(" \t\r\n") != std::string::npos))
        throw std::invalid_argument("Expected --image IMAGE");

    if (!opts.weights.empty() && opts.weights.size() != static_cast<std::size_t>(opts.replicas))
        throw std::invalid_argument("Expected one weight per replica in launch order");

    if (traffic.weights.empty()) traffic.weights.assign(traffic.endpoints.size(), 1);
    if (traffic.weights.size() != traffic.endpoints.size())
        throw std::invalid_argument("Expected one --endpoint-weights value per --endpoint");

    if (opts.mode == Mode::Capacity) {
        opts.capacity.start = std::min(opts.capacity.start, opts.capacity.maximum);
        traffic.stages = {{opts.capacity.start, opts.capacity.seconds}};
    }
    if (traffic.stages.empty()) traffic.stages.push_back(constant);
    else if (fixed_rate) throw std::invalid_argument("Use --stages without --rps or --duration");
    if (std::ranges::none_of(traffic.stages, [](Stage stage) { return stage.rps > 0; }))
        throw std::invalid_argument("At least one stage must send requests");
    return opts;
}

}
