cmake_minimum_required(VERSION 3.16)
project(btest VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BTEST_SOURCES
    src/btest_runner.c
    src/btest_assert_diff.c
    src/btest_prop_bench.c
    src/btest_report.c
)

# Compiled shared library target (outputs a single linkable libbtest.so)
add_library(btest SHARED ${BTEST_SOURCES})
set_target_properties(btest PROPERTIES
    OUTPUT_NAME btest
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(btest PRIVATE BTEST_SHARED_BUILD)
target_include_directories(btest
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(btest PUBLIC m)
endif()

# Single-header-only interface target
add_library(btest_single_header INTERFACE)
target_include_directories(btest_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(btest_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_btest_shared tests/test_btest.c)
target_link_libraries(test_btest_shared PRIVATE btest)
add_test(NAME test_btest_shared COMMAND test_btest_shared)

add_executable(test_btest_single_header tests/test_btest.c)
target_compile_definitions(test_btest_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_btest_single_header PRIVATE btest_single_header)
add_test(NAME test_btest_single_header COMMAND test_btest_single_header)
