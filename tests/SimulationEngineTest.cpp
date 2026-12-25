#include <gtest/gtest.h>
#include "SimulationEngine/SimulationEngine.hpp"

using namespace std::chrono_literals;

TEST(SimulationEngineTest, InitialTimeIsZero) {
    scalelab::SimulationEngine engine;

    EXPECT_EQ(engine.current_time(), 0ms);
}