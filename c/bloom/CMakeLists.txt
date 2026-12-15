cmake_minimum_required(VERSION 3.16)
project(bbloom VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BBLOOM_SOURCES
    src/bbloom_hash.c
    src/bbloom_filter.c
    src/bbloom_ops.c
)

# Compiled shared library target (outputs a single linkable libbbloom.so)
add_library(bbloom SHARED ${BBLOOM_SOURCES})
set_target_properties(bbloom PROPERTIES
    OUTPUT_NAME bbloom
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bbloom PRIVATE BBLOOM_SHARED_BUILD)
target_include_directories(bbloom
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bbloom PUBLIC m)
endif()

# Single-header-only interface target
add_library(bbloom_single_header INTERFACE)
target_include_directories(bbloom_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bbloom_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bbloom_shared EXCLUDE_FROM_ALL tests/test_bbloom.c)
target_link_libraries(test_bbloom_shared PRIVATE bbloom)
add_test(NAME test_bbloom_shared COMMAND test_bbloom_shared)

add_executable(test_bbloom_single_header EXCLUDE_FROM_ALL tests/test_bbloom.c)
target_compile_definitions(test_bbloom_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bbloom_single_header PRIVATE bbloom_single_header)
add_test(NAME test_bbloom_single_header COMMAND test_bbloom_single_header)
