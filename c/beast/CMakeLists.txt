cmake_minimum_required(VERSION 3.16)
project(bbeast VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BBEAST_SOURCES
    src/bbeast_http.c
    src/bbeast_ws.c
)

# Compiled shared library target (outputs a single linkable libbbeast.so)
add_library(bbeast SHARED ${BBEAST_SOURCES})
set_target_properties(bbeast PROPERTIES
    OUTPUT_NAME bbeast
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bbeast PRIVATE BBEAST_SHARED_BUILD)
target_include_directories(bbeast
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bbeast_single_header INTERFACE)
target_include_directories(bbeast_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bbeast_shared EXCLUDE_FROM_ALL tests/test_bbeast.c)
target_link_libraries(test_bbeast_shared PRIVATE bbeast)
add_test(NAME test_bbeast_shared COMMAND test_bbeast_shared)

add_executable(test_bbeast_single_header EXCLUDE_FROM_ALL tests/test_bbeast.c)
target_compile_definitions(test_bbeast_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bbeast_single_header PRIVATE bbeast_single_header)
add_test(NAME test_bbeast_single_header COMMAND test_bbeast_single_header)
