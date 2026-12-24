cmake_minimum_required(VERSION 3.16)
project(ScaleLab LANGUAGES CXX)

add_library(scalelab src/event_queue.cpp)
target_include_directories(scalelab PUBLIC src)
target_compile_features(scalelab PUBLIC cxx_std_20)
set_target_properties(scalelab PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
    target_compile_options(scalelab PRIVATE /W4)
else()
    target_compile_options(scalelab PRIVATE -Wall -Wextra -Wpedantic)
endif()

enable_testing()
add_executable(queue_tests tests/event_queue_test.cpp)
target_link_libraries(queue_tests PRIVATE scalelab)
add_test(NAME event_queue COMMAND queue_tests)
