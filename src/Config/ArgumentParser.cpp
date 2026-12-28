#include "ArgumentParser.hpp"

#include <charconv>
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
    if (command == "compare") {
        if (argc < 4 || !*argv[2] || !*argv[3] || *argv[2] == '-' || *argv[3] == '-')
            throw std::invalid_argument("Expected compare BASE CANDIDATE");
        opts.mode = Mode::Compare;
        opts.baseline = argv[2];
        opts.candidate = argv[3];
        first_flag = 4;
    } else if (command == "optimize") {
        opts.mode = Mode::Optimize;
    } else if (command != "run") {
        throw std::invalid_argument("Unknown command (see --help)");
    }
    if (argc % 2) throw std::invalid_argument("Missing option value");

    for (int i = first_flag; i < argc; i += 2) {
        std::string_view flag = argv[i], value = argv[i + 1];
        if (flag == "--image" && opts.mode != Mode::Compare) opts.image = value;
        else if (flag == "--repo" && opts.mode == Mode::Compare) opts.repo = value;
        else if (flag == "--replicas" && opts.mode == Mode::Optimize) {
            opts.replicas = number(value, 16);
            if (opts.replicas < 2) throw std::invalid_argument("Expected 2..16 replicas");
        } else if (flag == "--weights" && opts.mode == Mode::Optimize) {
            split_list(value, [&](auto weight) { opts.weights.push_back(number(weight, 1000)); });
        } else if (flag == "--strategies" && opts.mode == Mode::Optimize) {
            split_list(value, [&](auto name) { opts.strategies.emplace_back(name); });
        } else if (flag == "--rounds" && opts.mode == Mode::Optimize) opts.rounds = number(value, 9);
        else if (flag == "--port") opts.port = number(value, 65535);
        else if (flag == "--endpoint") opts.path = value;
        else if (flag == "--rps") opts.rps = number(value, 1000);
        else if (flag == "--duration") opts.seconds = number(value, 300);
        else throw std::invalid_argument("Unknown option: " + std::string(flag));
    }
    if (opts.mode != Mode::Compare && (opts.image.empty() || opts.image.front() == '-' ||
        opts.image.find_first_of(" \t\r\n") != std::string::npos))
        throw std::invalid_argument("Expected --image IMAGE");

    if (!opts.weights.empty() && opts.weights.size() != static_cast<std::size_t>(opts.replicas))
        throw std::invalid_argument("Expected one weight per replica in launch order");

    if (!opts.path.starts_with('/') || opts.path.find_first_of(" \t\r\n#") != std::string::npos)
        throw std::invalid_argument("Expected a path starting with /");
    return opts;
}

}
