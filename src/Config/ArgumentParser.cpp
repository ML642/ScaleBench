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
}

Options parse_arguments(int argc, char** argv) {
    Options opts;
    if (argc < 2 || std::string_view(argv[1]) != "run" || argc % 2)
        throw std::invalid_argument("Use scalebench run --image IMAGE (see --help)");
    for (int i = 2; i < argc; i += 2) {
        std::string_view flag = argv[i], value = argv[i + 1];
        if (flag == "--image") opts.image = value;
        else if (flag == "--port") opts.port = number(value, 65535);
        else if (flag == "--endpoint") opts.path = value;
        else if (flag == "--rps") opts.rps = number(value, 1000);
        else if (flag == "--duration") opts.seconds = number(value, 300);
        else throw std::invalid_argument("Unknown option: " + std::string(flag));
    }
    if (opts.image.empty() || opts.image.front() == '-' ||
        opts.image.find_first_of(" \t\r\n") != std::string::npos)
        throw std::invalid_argument("Expected --image IMAGE");
    if (!opts.path.starts_with('/') || opts.path.find_first_of(" \t\r\n#") != std::string::npos)
        throw std::invalid_argument("Expected a path starting with /");
    return opts;
}

}
