cmake_minimum_required(VERSION 3.16)
project(bicl VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BICL_SOURCES
    src/bicl_interval.c
    src/bicl_set.c
    src/bicl_map.c
)

# Compiled shared library target (outputs a single linkable libbicl.so)
add_library(bicl SHARED ${BICL_SOURCES})
set_target_properties(bicl PROPERTIES
    OUTPUT_NAME bicl
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bicl PRIVATE BICL_SHARED_BUILD)
target_include_directories(bicl
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bicl_single_header INTERFACE)
target_include_directories(bicl_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bicl_shared EXCLUDE_FROM_ALL tests/test_bicl.c)
target_link_libraries(test_bicl_shared PRIVATE bicl)
add_test(NAME test_bicl_shared COMMAND test_bicl_shared)

add_executable(test_bicl_single_header EXCLUDE_FROM_ALL tests/test_bicl.c)
target_compile_definitions(test_bicl_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bicl_single_header PRIVATE bicl_single_header)
add_test(NAME test_bicl_single_header COMMAND test_bicl_single_header)
