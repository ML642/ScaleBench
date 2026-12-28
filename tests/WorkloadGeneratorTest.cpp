#include <gtest/gtest.h>
#include "Workload/WorkloadGenerator.hpp"

using namespace std::chrono_literals;

TEST(WorkloadTest, InitialTimeIsZero) {

    scalebench::SimulationEngine engine;
    scalebench::WorkloadGenerator generator;

    generator.generate(engine,100,10s);

    int count = 0;

    while(engine.step()){
        ++count;
    }

    EXPECT_EQ(count,1000);
}