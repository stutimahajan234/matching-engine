cmake_minimum_required(VERSION 3.16)
project(MatchingEngine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Catch2 test framework (downloaded at configure time)
include(FetchContent)
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.7.1
)
FetchContent_MakeAvailable(Catch2)

# Warnings apply to our code only, not to Catch2
add_compile_options(-Wall -Wextra -Wpedantic)

# The engine as a library
add_library(lob engine/order_book.cpp)
target_include_directories(lob PUBLIC engine)

# Demo program
add_executable(matching_engine engine/main.cpp)
target_link_libraries(matching_engine PRIVATE lob)

# Benchmark
add_executable(bench bench/bench.cpp)
target_link_libraries(bench PRIVATE lob)

# Tests
enable_testing()
add_executable(tests tests/test_order_book.cpp tests/test_random.cpp)
target_link_libraries(tests PRIVATE lob Catch2::Catch2WithMain)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(tests)