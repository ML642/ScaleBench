cmake_minimum_required(VERSION 3.16)
project(ScaleBench LANGUAGES CXX)


add_library(simulation
    src/SimulationEngine/EventQueue.cpp
    src/SimulationEngine/SimulationEngine.cpp
    src/Service/Service.cpp
    src/Metrics/MetricsCollector.cpp
    src/Workload/WorkloadGenerator.cpp
    src/LoadBalancer/LoadBalancer.cpp
    src/LoadBalancer/Strategy.cpp
    src/Simulation/SimulationRunner.cpp
)

target_include_directories(simulation PUBLIC src)
target_compile_features(simulation PUBLIC cxx_std_20)
set_target_properties(simulation PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(simulation PRIVATE /W4)
else()
    target_compile_options(simulation PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(scalebench src/main.cpp src/Config/ArgumentParser.cpp)
target_link_libraries(scalebench PRIVATE simulation)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(CURL 7.66 QUIET)
    if(CURL_FOUND)
        target_sources(scalebench PRIVATE
            src/Benchmark/BenchmarkRunner.cpp
            src/Benchmark/Compare.cpp
            src/Benchmark/Optimize.cpp
            src/Docker/Container.cpp
            src/Docker/Image.cpp
            src/Git/Repository.cpp
            src/System/Command.cpp
            src/Http/HttpClient.cpp
            src/Metrics/BenchmarkReport.cpp
        )
        target_compile_definitions(scalebench PRIVATE SCALEBENCH_HTTP)
        target_compile_options(scalebench PRIVATE -Wall -Wextra -Wpedantic)
        target_link_libraries(scalebench PRIVATE CURL::libcurl)
    else()
        message(STATUS "Simulator only. Install libcurl4-openssl-dev to enable run and compare.")
    endif()
endif()

enable_testing()
add_executable(queue_tests tests/event_queue_test.cpp)
target_link_libraries(queue_tests PRIVATE simulation)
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
    tests/StrategyTest.cpp
)

target_link_libraries(simulation_engine_tests
    PRIVATE simulation GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(simulation_engine_tests)

add_test(NAME cli_help COMMAND scalebench --help)
add_test(NAME cli_simulate COMMAND scalebench simulate)
set_tests_properties(cli_simulate PROPERTIES PASS_REGULAR_EXPRESSION "Completed Requests: 1000")
add_test(NAME benchmark_invalid_rate COMMAND scalebench run --image example --rps 0)
set_tests_properties(benchmark_invalid_rate PROPERTIES WILL_FAIL TRUE)
