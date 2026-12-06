cmake_minimum_required(VERSION 3.20)
project(DistributedCrawler VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ENABLE_ASAN  "Build with AddressSanitizer" OFF)
option(ENABLE_UBSAN "Add UndefinedBehaviorSanitizer (needs: sudo dnf install libubsan)" OFF)
option(ENABLE_TSAN  "Build with ThreadSanitizer" OFF)
option(BUILD_TESTS  "Build unit tests" ON)

if(ENABLE_ASAN AND ENABLE_TSAN)
    message(FATAL_ERROR "ASan and TSan cannot be combined; pick one.")
endif()

# ---------------------------------------------------------------- dependencies
find_package(MPI REQUIRED COMPONENTS CXX)
find_package(OpenMP REQUIRED COMPONENTS CXX)
find_package(CURL REQUIRED)
find_package(nlohmann_json 3.10 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GUMBO REQUIRED IMPORTED_TARGET gumbo)
find_package(Threads REQUIRED)

# ---------------------------------------------------------------- warnings / sanitizers
set(DC_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
                -Wcast-align -Woverloaded-virtual -Wconversion -Wsign-conversion)

set(DC_SAN_FLAGS "")
if(ENABLE_ASAN)
    list(APPEND DC_SAN_FLAGS -fsanitize=address -fno-omit-frame-pointer -g)
endif()
if(ENABLE_UBSAN)
    list(APPEND DC_SAN_FLAGS -fsanitize=undefined -fno-sanitize-recover=undefined -g)
endif()
if(ENABLE_TSAN)
    list(APPEND DC_SAN_FLAGS -fsanitize=thread -fno-omit-frame-pointer -g)
endif()

# ---------------------------------------------------------------- core library
file(GLOB_RECURSE DC_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/src/*/*.cpp)

add_library(crawler_core STATIC ${DC_SOURCES})
target_include_directories(crawler_core PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_compile_options(crawler_core PRIVATE ${DC_WARNINGS})
target_compile_options(crawler_core PUBLIC ${DC_SAN_FLAGS})
target_link_options(crawler_core PUBLIC ${DC_SAN_FLAGS})
target_link_libraries(crawler_core PUBLIC
    MPI::MPI_CXX OpenMP::OpenMP_CXX CURL::libcurl
    nlohmann_json::nlohmann_json PkgConfig::GUMBO Threads::Threads)

# ---------------------------------------------------------------- executables
add_executable(crawler src/main.cpp)
target_compile_options(crawler PRIVATE ${DC_WARNINGS})
target_link_libraries(crawler PRIVATE crawler_core)

add_executable(bench_visited src/bench_visited.cpp)
target_compile_options(bench_visited PRIVATE ${DC_WARNINGS})
target_link_libraries(bench_visited PRIVATE crawler_core)

# ---------------------------------------------------------------- tests
if(BUILD_TESTS)
    find_package(GTest REQUIRED)
    enable_testing()
    file(GLOB DC_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*.cpp)
    add_executable(unit_tests ${DC_TEST_SOURCES})
    target_compile_options(unit_tests PRIVATE ${DC_WARNINGS})
    target_link_libraries(unit_tests PRIVATE crawler_core GTest::gtest GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(unit_tests DISCOVERY_TIMEOUT 30)
endif()

# End-to-end test (needs python3 + mpirun): crawls a generated site in all modes.
if(BUILD_TESTS)
    add_test(NAME e2e COMMAND ${CMAKE_SOURCE_DIR}/scripts/e2e_test.sh ${CMAKE_BINARY_DIR})
    set_tests_properties(e2e PROPERTIES TIMEOUT 300 LABELS e2e)
endif()
