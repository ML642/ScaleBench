#include "LoadBalancer/Strategy.hpp"
#include <array>
#include <gtest/gtest.h>

namespace scalebench {

TEST(Strategy, RoundRobinWrapsRegardlessOfLoad) {
    auto strategy = make_strategy(Strategy::RoundRobin);
    EXPECT_THROW(strategy->select({}), std::invalid_argument);
    std::array active{3u, 1u, 0u};
    for (unsigned i = 0; i < 10; ++i)
        EXPECT_EQ(strategy->select(active), i % active.size());
}

TEST(Strategy, LeastRequestsRotatesTiesAndTracksCompletions) {
    auto strategy = make_strategy(Strategy::LeastRequests);
    std::array active{3u, 1u, 1u};
    EXPECT_EQ(strategy->select(active), 1u);
    EXPECT_EQ(strategy->select(active), 2u);
    EXPECT_EQ(strategy->select(active), 1u);
    active[0] = 0;
    EXPECT_EQ(strategy->select(active), 0u);
}

TEST(Strategy, PowerOfTwoChoosesDistinctReplicas) {
    auto strategy = make_strategy(Strategy::PowerOfTwo);
    std::array active{3u, 1u};
    for (int i = 0; i < 100; ++i) {
        EXPECT_EQ(strategy->select(active), 1u);
        EXPECT_EQ(strategy->select(std::array{1u}), 0u);
    }
}

TEST(Strategy, RandomIsReproducibleAndInRange) {
    auto first = make_strategy(Strategy::Random, 73);
    auto second = make_strategy(Strategy::Random, 73);
    std::array<unsigned, 4> hits{};
    for (int i = 0; i < 200; ++i) {
        auto replica = first->select(hits);
        ASSERT_LT(replica, hits.size());
        EXPECT_EQ(replica, second->select(hits));
        ++hits[replica];
    }
    for (auto count : hits) EXPECT_GT(count, 0u);
}

TEST(Strategy, ShuffleVisitsEveryReplicaOnceEachCycle) {
    auto s = make_strategy(Strategy::Shuffle);
    for (int round = 0; round < 10; ++round) {
        std::array<unsigned, 5> hits{};
        for (unsigned i = 0; i < hits.size(); ++i) ++hits.at(s->select(hits));
        for (auto count : hits) EXPECT_EQ(count, 1u);
    }
}

TEST(Strategy, WeightedRoundRobinMaintainsProportions) {
    auto s = make_strategy(Strategy::WeightedRoundRobin, 42, std::array{3u, 2u, 1u});
    std::array<unsigned, 3> hits{};
    for (int i = 0; i < 60; ++i) ++hits.at(s->select(hits));
    EXPECT_EQ(hits, (std::array{30u, 20u, 10u}));
}

TEST(Strategy, WeightedLeastAccountsForLoadAndCapacity) {
    auto s = make_strategy(Strategy::WeightedLeastRequests, 42, std::array{4u, 1u});
    std::array<unsigned, 2> hits{};
    for (int i = 0; i < 50; ++i) ++hits.at(s->select(std::array{0u, 0u}));
    EXPECT_EQ(hits, (std::array{40u, 10u}));
    EXPECT_EQ(s->select(std::array{2u, 1u}), 0u);
    EXPECT_EQ(s->select(std::array{2u, 0u}), 1u);
    EXPECT_EQ(s->select(std::array{4u, 0u}), 1u);
    EXPECT_THROW(s->select(std::array{0u}), std::invalid_argument);
    EXPECT_THROW(make_strategy(Strategy::WeightedRoundRobin, 42, std::array{0u}), std::invalid_argument);
}

TEST(Strategy, EwmaReactsToLatencyAndRechecksSlowReplicas) {
    auto s = make_strategy(Strategy::LatencyEwma);
    std::array active{0u, 0u};
    EXPECT_EQ(s->select(active), 0u);
    EXPECT_EQ(s->select(active), 1u);
    s->observe(0, 10);
    s->observe(1, 25);
    EXPECT_EQ(s->select(active), 0u);
    EXPECT_EQ(s->select(std::array{2u, 0u}), 1u);
    s->observe(0, 110);
    EXPECT_EQ(s->select(active), 1u);
    bool revisited = false;
    for (int i = 0; i < 32; ++i) revisited |= s->select(active) == 0;
    EXPECT_TRUE(revisited);
}

}
