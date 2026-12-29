#include "NginxImport.hpp"
#include "Scenario.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace scalebench {
namespace {
using namespace std::chrono;
using Route = std::pair<std::string, std::string>;
using Json = nlohmann::json;

sys_seconds timestamp(std::string_view value) {
    std::tm t{};
    std::istringstream in{std::string(value)};
    in.imbue(std::locale::classic());
    in >> std::get_time(&t, "%d/%b/%Y:%H:%M:%S");
    char sign;
    std::string zone;
    in >> sign >> zone;
    if (!in || value.size() != 26 || (sign != '+' && sign != '-') ||
        zone.size() != 4 || zone.find_first_not_of("0123456789") != zone.npos)
        throw std::invalid_argument("Invalid timestamp");
    auto date = year(t.tm_year + 1900) / (t.tm_mon + 1) / t.tm_mday;
    int h = std::stoi(zone.substr(0, 2)), m = std::stoi(zone.substr(2));
    if (!date.ok() || h > 23 || m > 59 || t.tm_sec > 59)
        throw std::invalid_argument("Invalid date or offset");
    auto offset = (hours(h) + minutes(m)) * (sign == '+' ? 1 : -1);
    return sys_days(date) + hours(t.tm_hour) + minutes(t.tm_min) + seconds(t.tm_sec) - offset;
}

struct Entry {
    sys_seconds time;
    Route route;
};

Entry parse_line(std::string_view line) {
    const auto start = line.find(" [");
    const auto end = line.find("] \"", start);
    if (end == line.npos) throw std::invalid_argument("Expected common or combined access log");
    auto time = timestamp(line.substr(start + 2, end - start - 2));
    auto request = line.substr(end + 3);
    auto quote = request.find('"');
    if (quote == request.npos) throw std::invalid_argument("Incomplete request");
    request = request.substr(0, quote);
    if (request == "-") return {time, {}};
    auto first = request.find(' ');
    auto last = request.rfind(' ');
    if (first == last || !request.substr(last + 1).starts_with("HTTP/"))
        throw std::invalid_argument("Invalid request");
    auto path = request.substr(first + 1, last - first - 1);
    path = path.substr(0, path.find_first_of("?#"));
    return {time, {std::string(request.substr(0, first)), std::string(path)}};
}
}

std::string import_nginx(std::istream& input, const NginxImport& settings, std::ostream& diagnostics) {
    std::map<sys_seconds, int> rates;
    std::map<Route, int> counts;
    std::string line;
    std::size_t lines = 0, skipped = 0;
    int peak_count = 0;
    while (std::getline(input, line)) {
        ++lines;
        Entry entry;
        try {
            entry = parse_line(line);
        } catch (const std::invalid_argument& e) {
            throw std::invalid_argument("Log line " + std::to_string(lines) + ": " + e.what());
        }
        const auto& [method, path] = entry.route;
        bool write = method == "POST" || method == "PUT" || method == "PATCH" || method == "DELETE";
        if (method != "GET" && !(settings.include_writes && write)) {
            ++skipped;
            continue;
        }
        if (!path.starts_with('/') || path.find_first_of(" \\") != path.npos)
            throw std::invalid_argument("Unsupported path on line " + std::to_string(lines));
        if (++rates[entry.time] > 1000)
            throw std::invalid_argument("More than 1000 requests in one second");
        if (rates.rbegin()->first - rates.begin()->first >= seconds(300))
            throw std::invalid_argument("Select a log window of at most 300 seconds");
        peak_count = std::max(peak_count, ++counts[entry.route]);
        if (counts.size() > 256)
            throw std::invalid_argument("More than 256 endpoints. Filter or normalize dynamic paths first");
    }
    if (input.bad()) throw std::runtime_error("Cannot read access log");
    if (counts.empty()) throw std::invalid_argument("No eligible requests. Import defaults to GET only");

    Json config = {{"port", settings.port}};
    if (!settings.readiness_path.empty()) config["readiness_path"] = settings.readiness_path;
    for (const auto& [route, count] : counts) {
        const auto& [method, path] = route;
        int weight = peak_count <= 1000 ? count : std::max(1, (1000 * count + peak_count / 2) / peak_count);
        config["endpoints"].push_back({{"method", method}, {"path", path}, {"weight", weight}});
    }

    auto& stages = config["stages"];
    int previous = -1;
    for (auto time = rates.begin()->first; time <= rates.rbegin()->first; time += seconds(1)) {
        int rate = rates[time];
        if (rate == previous) {
            auto& duration = stages.back()["duration"];
            duration = duration.get<int>() + 1;
        } else {
            stages.push_back({{"rps", rate}, {"duration", 1}});
            previous = rate;
        }
    }

    // Validate with the same parser used by run, compare and optimize before writing anything.
    auto json = config.dump(2);
    std::istringstream generated(json);
    Options check;
    parse_scenario(generated, check);
    diagnostics << "Imported " << lines - skipped << " requests, skipped " << skipped
                << ". Review paths for sensitive data before sharing. Query strings removed.\n";
    if (settings.include_writes) diagnostics << "Writes enabled. Supply missing bodies and headers before running.\n";
    if (peak_count > 1000) diagnostics << "Endpoint weights rounded to fit 1..1000.\n";
    return json;
}

void import_log(const NginxImport& settings) {
    std::ifstream file;
    if (settings.file != "-") {
        file.open(settings.file);
        if (!file) throw std::invalid_argument("Cannot open access log");
    }
    std::cout << import_nginx(file.is_open() ? file : std::cin, settings, std::cerr) << '\n';
    if (!std::cout) throw std::runtime_error("Cannot write scenario");
}
}
