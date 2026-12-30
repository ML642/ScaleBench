#include "ComparisonReport.hpp"
#include "ComparisonPage.hpp"

#include <nlohmann/json.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace scalebench {
namespace {
using Json = nlohmann::json;

Json metrics(const BenchmarkResult& r) {
    auto latency = [&](double value) { return r.completed ? Json(value) : Json(nullptr); };
    return {{"completed", r.completed}, {"failed", r.failed}, {"unsent", r.unsent},
            {"throughput", r.throughput}, {"average", latency(r.average)},
            {"p95", latency(r.p95)}, {"p99", latency(r.p99)}};
}

Json series(const ComparisonSeries& s) {
    auto rounds = Json::array();
    for (const auto& r : s.rounds) rounds.push_back(metrics(r));
    return {{"summary", metrics(s.summary)}, {"rounds", std::move(rounds)}};
}
}

void write_comparison_report(const Options& options, const std::string& baseline,
                             const std::string& candidate, const std::vector<ComparisonRow>& rows) {
    namespace fs = std::filesystem;
    using namespace std::chrono;
    const auto name = options.project.empty() ? fs::canonical(options.repo).filename().string() : options.project;
    Json data = {{"format", "scalebench-1"}, {"project", name}, {"base", baseline}, {"candidate", candidate},
                 {"concurrency", options.concurrency},
                 {"timestamp", duration_cast<seconds>(system_clock::now().time_since_epoch()).count()},
                 {"stages", Json::array()}, {"rows", Json::array()}};
    for (const auto& stage : options.traffic.stages)
        data["stages"].push_back({{"rps", stage.rps}, {"seconds", stage.seconds}});
    for (const auto& row : rows)
        data["rows"].push_back({{"service", row.service}, {"stage", row.stage},
                                {"a", series(row.baseline)}, {"b", series(row.candidate)}});

    // Keep input text inert inside the JSON script, including a literal closing script tag.
    auto json = data.dump(-1, ' ', true, Json::error_handler_t::replace);
    for (auto pos = json.find('<'); pos != std::string::npos; pos = json.find('<', pos + 6))
        json.replace(pos, 1, "\\u003c");
    constexpr std::string_view page = comparison_page;
    constexpr std::string_view token = "__SCALEBENCH_DATA__";
    constexpr auto marker = page.find(token);
    static_assert(marker != page.npos);
    const fs::path path(options.report);
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << page.substr(0, marker) << json << page.substr(marker + token.size());
    out.close();
    if (!out) throw std::runtime_error("Cannot write comparison report: " + options.report);
    std::cout << "\nHTML report: " << options.report << '\n';
}
}
