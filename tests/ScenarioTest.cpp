#include "Benchmark/Capacity.hpp"
#include "Config/ArgumentParser.hpp"
#include "Config/Scenario.hpp"
#include "Metrics/Regression.hpp"
#include <gtest/gtest.h>
#include <sstream>

namespace scalebench {
namespace {

Options scenario(const std::string& json, const std::string& compose = {}, Mode mode = Mode::Run) {
    std::istringstream input(json);
    Options options;
    options.mode = mode;
    options.compose_file = compose;
    parse_scenario(input, options);
    return options;
}

TEST(Scenario, ComposeNamesUseSharedScheduleAndOptionalPorts) {
    const auto opts = scenario(R"({
        "services":[
          {"name":"API_v1","port":8080,"readiness_path":"/ready",
           "endpoints":[{"method":"POST","path":"/","weight":3}]},
          {"name":"frontend.web","endpoints":[{"path":"/"}]}
        ], "rps":4,"duration":2
    })", "compose.yaml");
    ASSERT_EQ(opts.services.size(), 2u);
    EXPECT_EQ(opts.services[0].name, "API_v1");
    EXPECT_EQ(opts.services[0].port, 8080);
    EXPECT_EQ(opts.services[0].readiness.path, "/ready");
    EXPECT_TRUE(opts.services[1].image.empty());
    EXPECT_EQ(opts.services[1].port, 0);
    std::vector<int> counts(2);
    for (const auto& request : schedule(opts.traffic))
        ++counts.at(opts.traffic.endpoints.at(request.endpoint).service);
    EXPECT_EQ(counts, (std::vector<int>{6, 2}));
}

TEST(Scenario, ComposeNeedsNamedTargetsAndNoImageOverrides) {
    for (auto config : {
        R"({"endpoints":[{"path":"/"}]})",
        R"({"services":[{"name":"web","image":"nginx","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","port":0,"endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"--help","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","endpoints":[{"path":"/"}]},
                        {"name":"web","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","endpoints":[{"method":"POST","path":"/"}]}]})"
    }) {
        EXPECT_THROW(scenario(config, "compose.yaml"), std::invalid_argument) << config;
    }
    EXPECT_THROW(scenario(R"({"services":[{"name":"web","endpoints":[{"path":"/"}]}]})"),
                 std::invalid_argument);
}

TEST(Scenario, CompareRequiresComposeForServiceTargets) {
    const auto json = R"({"services":[{"name":"web","endpoints":[{"path":"/"}]}]})";
    auto options = scenario(json, "stack.yaml", Mode::Compare);
    ASSERT_EQ(options.services.size(), 1u);
    EXPECT_EQ(options.services.front().name, "web");
    EXPECT_THROW(scenario(json, "stack.yaml", Mode::Optimize), std::invalid_argument);
    EXPECT_THROW(scenario(R"({"services":[{"name":"web","image":"nginx","endpoints":[{"path":"/"}]}]})",
                          "", Mode::Compare), std::invalid_argument);
}

Options parse(std::vector<std::string> arguments) {
    std::vector<char*> argv;
    for (auto& arg : arguments) argv.push_back(arg.data());
    return parse_arguments(static_cast<int>(argv.size()), argv.data());
}

TEST(Capacity, ParsesDiscoveryAndOverrides) {
    auto opts = parse({"sb", "capacity", "--duration", "3", "--max-rps", "20",
                       "--max-error-rate", "0.5", "--concurrency", "17"});
    EXPECT_EQ(opts.mode, Mode::Capacity);
    EXPECT_TRUE(opts.find_compose && opts.discover_http);
    EXPECT_EQ(opts.concurrency, 17);
    EXPECT_EQ(opts.capacity.max_error_percent, 0.5);
    EXPECT_EQ(opts.traffic.describe(), "20 RPS for 3 s");
    EXPECT_THROW(parse({"sb", "capacity", "--precision", "0"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "capacity", "--rps", "5"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "capacity", "--max-error-rate", "nan"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--max-rps", "10"}), std::invalid_argument);
}

TEST(Capacity, RefinesBoundaryAndRequiresConfirmation) {
    CapacitySettings limits;
    limits.precision = 1;
    int attempts = 0;
    auto range = search_capacity(limits, [&](int rate) {
        bool reject = rate > 100 || (rate == 100 && ++attempts == 2);
        return CapacitySample{double(rate), 0, reject ? Verdict::Latency : Verdict::Pass};
    });
    EXPECT_EQ(attempts, 2);
    EXPECT_EQ(range.confirmed, 99);
    EXPECT_EQ(range.rejected, 100);
}

TEST(Capacity, HandlesBoundsAndInterruption) {
    for (int threshold : {0, 1, 17, 256, 999, 1000}) {
        auto range = search_capacity({}, [&](int rate) {
            return CapacitySample{double(rate), 0, rate <= threshold ? Verdict::Pass : Verdict::Goodput};
        });
        EXPECT_LE(range.confirmed, threshold);
        if (threshold == 1000) {
            EXPECT_EQ(range.confirmed, threshold);
            EXPECT_EQ(range.rejected, 0);
        } else {
            EXPECT_GT(range.rejected, threshold);
            EXPECT_LE(range.rejected - range.confirmed, 10);
            EXPECT_EQ(range.confirmed > 0, threshold > 0);
        }
    }
    auto interrupted = search_capacity({}, [](int rate) {
        return CapacitySample{double(rate), 0, rate == 50 ? Verdict::Pass : Verdict::Interrupted};
    });
    EXPECT_EQ(interrupted.confirmed, 0);
}

TEST(Capacity, ChecksSuccessfulThroughputLatencyAndPool) {
    auto check = [](BenchmarkResult r, bool blocked = false) {
        return assess_capacity({}, 100, r, blocked).verdict;
    };
    EXPECT_EQ(check({100, 1, 0, 100, 1, 200, 201}), Verdict::Pass);
    EXPECT_EQ(check({100, 2, 0, 100, 1, 1, 1}), Verdict::ErrorRate);
    EXPECT_EQ(check({100, 0, 0, 100, 1, 201, 202}), Verdict::Latency);
    EXPECT_EQ(check({100, 0, 0, 98, 1, 1, 1}), Verdict::Goodput);
    EXPECT_EQ(check({95, 0, 5, 95, 1, 1, 1}, true), Verdict::Pool);
    EXPECT_EQ(check({}), Verdict::Empty);
}

TEST(Scenario, ConcurrencyAcrossHttpCommands) {
    EXPECT_EQ(parse({"sb", "run", "--image", "demo"}).concurrency, 32);
    EXPECT_EQ(parse({"sb", "run", "--image", "demo", "--concurrency", "1"}).concurrency, 1);
    EXPECT_EQ(parse({"sb", "compare", "a", "b", "--concurrency", "128"}).concurrency, 128);
    EXPECT_EQ(parse({"sb", "optimize", "--image", "demo", "--concurrency", "4096"}).concurrency, 4096);
}

TEST(Scenario, RejectsInvalidConcurrency) {
    for (auto value : {"0", "-1", "1.5", "4097", "abc", ""})
        EXPECT_THROW(parse({"sb", "run", "--image", "demo", "--concurrency", value}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--concurrency"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--concurrency", "2", "--concurrency", "4"}),
                 std::invalid_argument);
}

TEST(Scenario, MonitoringAndRegressionFlags) {
    EXPECT_TRUE(parse({"sb", "optimize", "--monitor", "--image", "demo"}).monitor);
    EXPECT_FALSE(parse({"sb", "run", "--image", "demo"}).monitor);
    EXPECT_THROW(parse({"sb", "run", "--image", "demo", "--monitor", "--monitor"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--image", "demo", "--fail-on-p95-regression", "5"}), std::invalid_argument);
    for (auto v : {"-1", "nan", "inf", "1x", "", "101"})
        EXPECT_THROW(parse({"sb", "compare", "a", "b", "--fail-on-throughput-regression", v}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--fail-on-p95-regression", "0",
                        "--fail-on-p95-regression", "2"}), std::invalid_argument);
}

TEST(Regression, EvaluatesOverallLimitsAndRejectsIncompleteData) {
    auto opts = parse({"sb", "compare", "a", "b", "--monitor", "--fail-on-p95-regression", "10",
                       "--fail-on-p99-regression", "0.5", "--fail-on-throughput-regression", "5"});
    BenchmarkResult a{10, 0, 0, 100, 90, 100, 200};
    BenchmarkResult b{10, 0, 0, 94, 90, 110, 202};
    EXPECT_TRUE(check_regressions(Options{}, a, b).empty());
    auto checks = check_regressions(opts, a, b);
    ASSERT_EQ(checks.size(), 3u);
    EXPECT_TRUE(checks[0].passed());
    EXPECT_FALSE(checks[1].passed());
    EXPECT_FALSE(checks[2].passed());
    for (const auto& c : check_regressions(opts, b, a)) EXPECT_TRUE(c.passed());
    a.p95 = 0;
    EXPECT_FALSE(check_regressions(opts, a, b).front().passed());
    b.unsent = 1;
    for (const auto& c : check_regressions(opts, a, b)) EXPECT_FALSE(c.change);
}

TEST(Scenario, ComparisonReportOptions) {
    const auto opts = parse({"sb", "compare", "a", "b", "--project", "App", "--report", "build/out.html"});
    EXPECT_EQ(opts.project, "App");
    EXPECT_EQ(opts.report, "build/out.html");
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--project", "App"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--image", "demo", "--report", "out.html"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--report", "a.html", "--report", "b.html"}),
                 std::invalid_argument);
    for (auto path : {"./traffic.json", "app/stack.yaml"}) {
        try {
            parse({"sb", "compare", "a", "b", "--repo", "app", "--compose", "stack.yaml",
                   "--config", "traffic.json", "--report", path});
            FAIL() << "Allowed report to overwrite " << path;
        } catch (const std::invalid_argument& e) {
            EXPECT_STREQ(e.what(), "Choose a separate output file for --report");
        }
    }
}

TEST(Scenario, AutomaticComposeNeedsNoScenario) {
    auto local = parse({"sb", "run"});
    EXPECT_TRUE(local.find_compose && local.discover_http && local.monitor);
    EXPECT_EQ(local.readiness_timeout, 90);
    EXPECT_TRUE(local.traffic.endpoints.empty());
    EXPECT_EQ(local.traffic.duration(), 20);
    ASSERT_EQ(local.traffic.stages.size(), 4u);
    EXPECT_EQ(local.traffic.stages.back().rps, 200);
    EXPECT_EQ(parse({"sb", "run", "--duration", "3"}).traffic.duration(), 3);
    auto stack = parse({"sb", "run", "--compose", "stack.yaml", "--rps", "42"});
    EXPECT_TRUE(stack.discover_http);
    EXPECT_EQ(stack.traffic.stages.size(), 1u);
    EXPECT_EQ(stack.traffic.stages.front().rps, 42);
    auto compare = parse({"sb", "compare", "a", "b", "--compose", "--stages", "10:1,20:2",
                          "--readiness-timeout", "150"});
    EXPECT_TRUE(compare.find_compose && compare.discover_http);
    EXPECT_EQ(compare.readiness_timeout, 150);
    EXPECT_EQ(compare.traffic.duration(), 3);
    auto image = parse({"sb", "run", "--image", "demo"});
    EXPECT_FALSE(image.uses_compose());
    EXPECT_EQ(image.readiness_timeout, 15);
}

TEST(Scenario, RejectsInvalidComposeFlags) {
    EXPECT_THROW(parse({"sb", "run", "--compose", "stack.yaml", "--port", "80"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--compose", "--readiness-timeout", "0"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--compose", "--readiness-timeout", "601"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "optimize", "--compose", "stack.yaml", "--image", "demo"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--compose", "--report", "docker-compose.yml"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--service", "web"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--rounds", "2"}), std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--compose", "../stack.yaml", "--config", "traffic.json"}),
                 std::invalid_argument);
    EXPECT_THROW(parse({"sb", "compare", "a", "b", "--compose", "/stack.yaml", "--config", "traffic.json"}),
                 std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--service", "web", "--compose", "stack.yaml", "--config", "traffic.json"}),
                 std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--compose", "a", "--compose", "b", "--config", "traffic.json"}),
                 std::invalid_argument);
    EXPECT_THROW(parse({"sb", "run", "--image", "demo", "--config", "traffic.json", "--compose", "a"}),
                 std::invalid_argument);
}

TEST(Scenario, MixedMethodsOnSamePathAndGetOnlyProbe) {
    auto opts = scenario(R"({
        "image":"demo","port":8080,
        "endpoints":[
          {"method":"POST","path":"/items","weight":2,"body":{"id":7}},
          {"path":"/items","headers":{"Accept":"application/json"}}
        ],
        "stages":[{"duration":2,"rps":3},{"duration":1,"rps":0}]
    })");
    EXPECT_EQ(opts.port, 8080);
    EXPECT_EQ(opts.image, "demo");
    const auto& t = opts.traffic;
    EXPECT_EQ(t.duration(), 3);
    EXPECT_EQ(schedule(t).size(), 6u);
    EXPECT_EQ(t.weights, (std::vector<unsigned>{2, 1}));
    EXPECT_EQ(t.readiness.method, "GET");
    EXPECT_EQ(t.readiness.headers, (std::vector<std::string>{"Accept: application/json"}));
    ASSERT_EQ(t.endpoints.size(), 2u);
    EXPECT_EQ(t.endpoints[0].body, R"({"id":7})");
    EXPECT_EQ(t.endpoints[0].headers, (std::vector<std::string>{"Content-Type: application/json"}));
    EXPECT_FALSE(t.endpoints[1].body);
}

TEST(Scenario, CustomContentTypeAndStandaloneProbe) {
    auto opts = scenario(R"({"readiness_path":"/ready","endpoints":[
        {"path":"/data","method":"PATCH","headers":{"content-type":"text/csv"},"body":"a,b"}
    ]})");
    const auto& ep = opts.traffic.endpoints.at(0);
    EXPECT_EQ(ep.body, "a,b");
    EXPECT_EQ(ep.headers, (std::vector<std::string>{"content-type: text/csv"}));
    EXPECT_EQ(opts.traffic.readiness.path, "/ready");
    EXPECT_EQ(opts.traffic.readiness.method, "GET");
    EXPECT_TRUE(opts.traffic.readiness.headers.empty());
}

TEST(Scenario, RejectsInvalidRequestsBeforeDockerStarts) {
    for (auto json : {
        R"({)", R"({"endpoints":[]})",
        R"({"endpoints":[{"path":"/","method":"POST"}]})",
        R"({"endpoints":[{"path":"/","method":"INVALID"}]})",
        R"({"endpoints":[{"path":"/","body":"oops"}]})",
        R"({"endpoints":[{"path":"/","weight":-1}]})",
        R"({"endpoints":[{"path":"http://example.org"}]})",
        R"({"endpoints":[{"path":"/","headers":{"X-Test":"a\r\nb"}}]})",
        R"({"endpoints":[{"path":"/","headers":{"content-length":"123"}}]})",
        R"({"endpoints":[{"path":"/","metho":"POST"}]})",
        R"({"endpoints":[{"path":"/"}],"duration":10,"stages":[{"duration":1,"rps":1}]})"
    }) {
        EXPECT_THROW(scenario(json), std::invalid_argument) << json;
    }
}
}
}

namespace scalebench {
TEST(Scenario, RoutesIdenticalPathsToDifferentServicesWithOneSchedule) {
    auto options = scenario(R"({
        "services":[
            {"name":"web","image":"nginx","endpoints":[{"path":"/","weight":3}]},
            {"name":"orders","image":"demo","port":8080,"readiness_path":"/ready",
             "endpoints":[{"path":"/","method":"POST","body":{"id":1}}]}
        ],
        "rps":10,"duration":2
    })");
    ASSERT_EQ(options.services.size(), 2u);
    EXPECT_EQ(options.services[0].port, 80);
    EXPECT_EQ(options.services[0].readiness.path, "/");
    EXPECT_EQ(options.services[1].port, 8080);
    EXPECT_EQ(options.services[1].readiness.path, "/ready");
    auto plan = schedule(options.traffic);
    EXPECT_EQ(plan.size(), 20u);
    std::vector<int> counts(2);
    for (auto& request : plan) ++counts.at(options.traffic.endpoints.at(request.endpoint).service);
    EXPECT_EQ(counts, (std::vector<int>{15, 5}));
}

TEST(Scenario, ServicesMustBeUnambiguousAndIndependentlyReady) {
    for (auto config : {
        R"({"services":[]})",
        R"({"image":"demo","services":[{"name":"web","image":"demo","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","image":"-x","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","image":"demo","endpoints":[{"path":"/"}]},
                        {"name":"web","image":"demo2","endpoints":[{"path":"/"}]}]})",
        R"({"services":[{"name":"web","image":"demo","endpoints":[{"path":"/"}]},
                        {"name":"api","image":"demo2","endpoints":[{"path":"/","method":"POST"}]}]})"
    }) {
        EXPECT_THROW(scenario(config), std::invalid_argument) << config;
    }
}
}
