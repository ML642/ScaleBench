#include "Config/ArgumentParser.hpp"
#include <gtest/gtest.h>
#include <algorithm>

namespace scalebench {
namespace {
using namespace std::chrono_literals;

Traffic parse(std::vector<std::string> args) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    return parse_arguments(static_cast<int>(args.size()), argv.data()).traffic;
}

TEST(TrafficPlan, DefaultStillRunsOnePathAtTenRps) {
    auto t = parse({"bench", "run", "--image", "demo"});
    ASSERT_EQ(t.endpoints.size(), 1u);
    EXPECT_EQ(t.endpoints.front().path, "/");
    auto plan = schedule(t);
    ASSERT_EQ(plan.size(), 50u);
    EXPECT_EQ(plan.back().offset, 4900ms);
}

TEST(TrafficPlan, RepeatsTheSameWeightedMixAcrossStagesAndTrials) {
    auto t = parse({"bench", "compare", "a", "b", "--endpoint", "/a", "--endpoint",
                    "/b?q=x,y", "--endpoint-weights", "7,3", "--stages", "10:1,0:2,20:1"});
    auto a = schedule(t);
    auto b = schedule(t);
    ASSERT_EQ(a.size(), 30u);
    ASSERT_EQ(b.size(), a.size());
    EXPECT_EQ(a[9].offset, 900ms);
    EXPECT_EQ(a[9].deadline, 1s);
    EXPECT_EQ(a[10].offset, 3s);
    EXPECT_EQ(a[9].stage, 0u);
    EXPECT_EQ(a[10].stage, 2u);
    EXPECT_EQ(a.back().offset, 3950ms);
    EXPECT_EQ(a.back().deadline, 4s);
    EXPECT_EQ(std::ranges::count(a, 0u, &ScheduledRequest::endpoint), 21);
    for (std::size_t i = 0; i < a.size(); ++i)
        EXPECT_EQ(a[i].endpoint, b[i].endpoint);
}

TEST(TrafficPlan, EqualSharesDoNotDependOnReplicaWeights) {
    auto t = parse({"bench", "optimize", "--image", "demo", "--endpoint", "/a",
                    "--endpoint", "/b", "--weights", "3,2,1", "--duration", "1"});
    EXPECT_EQ(std::ranges::count(schedule(t), 1u, &ScheduledRequest::endpoint), 5);
}

TEST(TrafficPlan, RejectsInvalidAndConflictingOptions) {
    for (const auto& args : std::vector<std::vector<std::string>>{
             {"--stages", "100"}, {"--stages", "0:2"}, {"--stages", "1:300,1:1"},
             {"--stages", "10:1", "--rps", "3"}, {"--duration", "2", "--stages", "10:1"},
             {"--endpoint", "/a", "--endpoint", "https://example.com"},
             {"--endpoint", "/", "--endpoint", "/"}, {"--endpoint-weights", "1,2"},
             {"--endpoint-weights", "0"}}) {
        std::vector<std::string> cmd{"bench", "run", "--image", "demo"};
        cmd.insert(cmd.end(), args.begin(), args.end());
        EXPECT_THROW(parse(cmd), std::invalid_argument);
    }
}
}
}
