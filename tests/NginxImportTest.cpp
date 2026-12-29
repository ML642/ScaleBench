#include "Config/NginxImport.hpp"
#include "Config/Scenario.hpp"
#include <gtest/gtest.h>
#include <sstream>

namespace scalebench {
namespace {
Options convert(const std::string& log, NginxImport settings = {}) {
    std::istringstream input(log);
    std::ostringstream diagnostics;
    auto json = import_nginx(input, settings, diagnostics);
    EXPECT_EQ((json + diagnostics.str()).find("secret"), std::string::npos);
    std::istringstream generated(json);
    Options options;
    parse_scenario(generated, options);
    return options;
}

TEST(NginxImport, GroupsQueriesAndKeepsPausesAcrossTimeZones) {
    auto options = convert(R"(secret - - [01/Jan/2026:00:00:02 +0000] "GET /b HTTP/2.0" 500 0
secret - - [01/Jan/2026:01:00:00 +0100] "GET /a?token=secret HTTP/1.1" 200 10 "-" "secret"
secret - - [31/Dec/2025:19:00:00 -0500] "GET /a HTTP/1.1" 200 10
secret - - [01/Jan/2026:00:00:01 +0000] "DELETE /secret HTTP/1.1" 204 0
)");
    auto& t = options.traffic;
    EXPECT_EQ(t.weights, (std::vector<unsigned>{2, 1}));
    ASSERT_EQ(t.endpoints.size(), 2u);
    EXPECT_EQ(t.endpoints[0].path, "/a");
    EXPECT_EQ(t.duration(), 3);
    ASSERT_EQ(t.stages.size(), 3u);
    EXPECT_EQ(t.stages[1].rps, 0);
    EXPECT_EQ(schedule(t).size(), 3u);
}

TEST(NginxImport, WritesRequireOptInAndReadiness) {
    std::string log = R"(- - - [29/Dec/2026:10:00:00 +0000] "POST /items HTTP/1.1" 201 0
- - - [29/Dec/2026:10:00:01 +0000] "POST /items HTTP/1.1" 201 0
)";
    EXPECT_THROW(convert(log), std::invalid_argument);
    NginxImport settings;
    settings.include_writes = true;
    settings.port = 8080;
    EXPECT_THROW(convert(log, settings), std::invalid_argument);
    settings.readiness_path = "/ready";
    auto options = convert(log, settings);
    EXPECT_EQ(options.port, 8080);
    EXPECT_EQ(options.traffic.readiness.path, "/ready");
    EXPECT_EQ(options.traffic.endpoints.at(0).method, "POST");
    EXPECT_FALSE(options.traffic.endpoints.at(0).body);
    ASSERT_EQ(options.traffic.stages.size(), 1u);
    EXPECT_EQ(options.traffic.stages[0].seconds, 2);
}

TEST(NginxImport, RejectsInvalidLogsAndExcessLoad) {
    EXPECT_THROW(convert("invalid"), std::invalid_argument);
    EXPECT_THROW(convert(""), std::invalid_argument);
    std::string line = "- - - [29/Dec/2026:10:00:00 +0000] \"GET / HTTP/1.1\" 200 1\n";
    EXPECT_THROW(convert(line + "- - - [29/Dec/2026:10:05:00 +0000] \"GET / HTTP/1.1\" 200 1\n"),
                 std::invalid_argument);
    std::string busy;
    for (int i = 0; i < 1001; ++i) busy += line;
    EXPECT_THROW(convert(busy), std::invalid_argument);
}
}
}
