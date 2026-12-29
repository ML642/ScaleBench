#include "Config/Scenario.hpp"
#include <gtest/gtest.h>
#include <sstream>

namespace scalebench {
namespace {

Options scenario(const std::string& json) {
    std::istringstream input(json);
    Options options;
    parse_scenario(input, options);
    return options;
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
