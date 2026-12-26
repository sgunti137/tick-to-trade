cmake_minimum_required(VERSION 3.24)
project(tick_to_trade LANGUAGES CXX)

option(TTT_BUILD_TESTS "Build unit tests" ON)
option(TTT_BUILD_FUZZERS "Build libFuzzer targets (needs Clang with compiler-rt)" OFF)
option(TTT_WERROR "Treat warnings as errors" OFF)
set(TTT_SANITIZE "" CACHE STRING "Sanitizers to enable, for example address,undefined")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(TTT_SANITIZE)
  add_compile_options(-fsanitize=${TTT_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${TTT_SANITIZE})
endif()

add_library(ttt INTERFACE)
target_include_directories(ttt INTERFACE include)

# Our own warnings, kept off the interface so third-party code is not affected.
add_library(ttt_warnings INTERFACE)
target_compile_options(ttt_warnings INTERFACE
  -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wold-style-cast
  $<$<BOOL:${TTT_WERROR}>:-Werror>)

foreach(tool IN ITEMS itch_check itch_bbo itch_gen itch_bench)
  add_executable(${tool} tools/${tool}.cpp)
  target_link_libraries(${tool} PRIVATE ttt ttt_warnings)
endforeach()

if(TTT_BUILD_TESTS)
  enable_testing()
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/releases/download/v1.15.2/googletest-1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  set(INSTALL_GTEST OFF)
  FetchContent_MakeAvailable(googletest)
  include(GoogleTest)

  add_executable(ttt_tests
    tests/decoder_test.cpp
    tests/file_reader_test.cpp
    tests/reference_book_test.cpp
    tests/market_test.cpp
    tests/moldudp64_test.cpp
    tests/differential_test.cpp)
  target_link_libraries(ttt_tests PRIVATE ttt ttt_warnings GTest::gtest_main)
  gtest_discover_tests(ttt_tests)

  # End to end: generate a feed, then check it with the real tools.
  add_test(NAME cli_generate COMMAND itch_gen ${CMAKE_BINARY_DIR}/cli.itch --messages 200000 --seed 7)
  add_test(NAME cli_check COMMAND itch_check ${CMAKE_BINARY_DIR}/cli.itch --audit-every 50000)
  set_tests_properties(cli_generate PROPERTIES FIXTURES_SETUP cli_feed)
  set_tests_properties(cli_check PROPERTIES FIXTURES_REQUIRED cli_feed)
endif()

if(TTT_BUILD_FUZZERS)
  add_executable(fuzz_replay fuzz/fuzz_replay.cpp)
  target_link_libraries(fuzz_replay PRIVATE ttt ttt_warnings)
  target_compile_options(fuzz_replay PRIVATE -fsanitize=fuzzer)
  target_link_options(fuzz_replay PRIVATE -fsanitize=fuzzer)
endif()
