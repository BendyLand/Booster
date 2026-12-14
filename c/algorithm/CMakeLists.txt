cmake_minimum_required(VERSION 3.16)
project(balgo VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BALGO_SOURCES
    src/balgo_search.c
    src/balgo_sequence.c
    src/balgo_numeric_util.c
    src/balgo_string.c
)

# Compiled shared library target (outputs a single linkable libbalgo.so)
add_library(balgo SHARED ${BALGO_SOURCES})
set_target_properties(balgo PROPERTIES
    OUTPUT_NAME balgo
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(balgo PRIVATE BALGO_SHARED_BUILD)
target_include_directories(balgo
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(balgo_single_header INTERFACE)
target_include_directories(balgo_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_balgo_shared EXCLUDE_FROM_ALL tests/test_balgo.c)
target_link_libraries(test_balgo_shared PRIVATE balgo)
add_test(NAME test_balgo_shared COMMAND test_balgo_shared)

add_executable(test_balgo_single_header EXCLUDE_FROM_ALL tests/test_balgo.c)
target_compile_definitions(test_balgo_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_balgo_single_header PRIVATE balgo_single_header)
add_test(NAME test_balgo_single_header COMMAND test_balgo_single_header)
