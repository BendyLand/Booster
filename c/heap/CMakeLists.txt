cmake_minimum_required(VERSION 3.16)
project(bheap VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BHEAP_SOURCES
    src/bheap_common.c
    src/bheap_pairing.c
    src/bheap_dary.c
)

# Compiled shared library target (outputs a single linkable libbheap.so)
add_library(bheap SHARED ${BHEAP_SOURCES})
set_target_properties(bheap PROPERTIES
    OUTPUT_NAME bheap
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bheap PRIVATE BHEAP_SHARED_BUILD)
target_include_directories(bheap
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bheap_single_header INTERFACE)
target_include_directories(bheap_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bheap_shared EXCLUDE_FROM_ALL tests/test_bheap.c)
target_link_libraries(test_bheap_shared PRIVATE bheap)
add_test(NAME test_bheap_shared COMMAND test_bheap_shared)

add_executable(test_bheap_single_header EXCLUDE_FROM_ALL tests/test_bheap.c)
target_compile_definitions(test_bheap_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bheap_single_header PRIVATE bheap_single_header)
add_test(NAME test_bheap_single_header COMMAND test_bheap_single_header)
