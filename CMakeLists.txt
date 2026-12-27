cmake_minimum_required(VERSION 3.16)
project(ScaleLab LANGUAGES CXX)


add_library(scalelab
    src/event_queue.cpp
    src/SimulationEngine/SimulationEngine.cpp
    src/Service/Service.cpp
    src/Metrics/MetricsCollector.cpp
    src/Workload/WorkloadGenerator.cpp
    src/LoadBalancer/LoadBalancer.cpp
)

target_include_directories(scalelab PUBLIC src)
target_compile_features(scalelab PUBLIC cxx_std_20)
set_target_properties(scalelab PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(scalelab PRIVATE /W4)
else()
    target_compile_options(scalelab PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(scalelab_cli src/main.cpp)
target_link_libraries(scalelab_cli PRIVATE scalelab)

enable_testing()
add_executable(queue_tests tests/event_queue_test.cpp)
target_link_libraries(queue_tests PRIVATE scalelab)
add_test(NAME event_queue COMMAND queue_tests)

include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)

FetchContent_MakeAvailable(googletest)

add_executable(simulation_engine_tests
    tests/SimulationEngineTest.cpp
    tests/WorkloadGeneratorTest.cpp
)

target_link_libraries(simulation_engine_tests
    PRIVATE scalelab GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(simulation_engine_tests)