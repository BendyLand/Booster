cmake_minimum_required(VERSION 3.16)
project(bintr VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BINTR_SOURCES
    src/bintr_lists_hash.c
    src/bintr_trees.c
)

# Compiled shared library target (outputs a single linkable libbintr.so)
add_library(bintr SHARED ${BINTR_SOURCES})
set_target_properties(bintr PROPERTIES
    OUTPUT_NAME bintr
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bintr PRIVATE BINTR_SHARED_BUILD)
target_include_directories(bintr
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bintr_single_header INTERFACE)
target_include_directories(bintr_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bintr_shared EXCLUDE_FROM_ALL tests/test_bintr.c)
target_link_libraries(test_bintr_shared PRIVATE bintr)
add_test(NAME test_bintr_shared COMMAND test_bintr_shared)

add_executable(test_bintr_single_header EXCLUDE_FROM_ALL tests/test_bintr.c)
target_compile_definitions(test_bintr_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bintr_single_header PRIVATE bintr_single_header)
add_test(NAME test_bintr_single_header COMMAND test_bintr_single_header)
