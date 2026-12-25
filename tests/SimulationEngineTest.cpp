#include <gtest/gtest.h>
#include "SimulationEngine/SimulationEngine.hpp"

using namespace std::chrono_literals;

TEST(SimulationEngineTest, InitialTimeIsZero) {
    scalelab::SimulationEngine engine;

    EXPECT_EQ(engine.current_time(), 0ms);
}


TEST(SimulationEngineTest, StepAdvancesTimeToNextEvent){
    scalelab::SimulationEngine engine;


    engine.schedule({30ms,1 });
    engine.schedule({10ms,2});

    auto event = engine.step();

    ASSERT_TRUE(event.has_value());

    EXPECT_EQ(event->id, 2);
    EXPECT_EQ(event->at, 10ms);
    EXPECT_EQ(engine.current_time(), 10ms);
}


TEST(SimulationEngineTest, EmptyStepDoesntChangeTheTime){
    scalelab::SimulationEngine engine;

    engine.schedule({10ms,1});

    ASSERT_TRUE(engine.step().has_value());

    auto event = engine.step();

    EXPECT_FALSE(event.has_value());
    EXPECT_EQ(engine.current_time(),10ms);
}

TEST(SimulationEngineTest, CantSchedulePastEvent){
    scalelab::SimulationEngine engine;
    engine.schedule({10ms,1});
    
    ASSERT_TRUE(engine.step().has_value());

    EXPECT_THROW(engine.schedule({5ms,2}),std::invalid_argument);

}

