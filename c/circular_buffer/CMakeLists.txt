cmake_minimum_required(VERSION 3.16)
project(bcbuf VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BCBUF_SOURCES
    src/bcbuf_ring.c
    src/bcbuf_vring.c
)

# Compiled shared library target (outputs a single linkable libbcbuf.so)
add_library(bcbuf SHARED ${BCBUF_SOURCES})
set_target_properties(bcbuf PROPERTIES
    OUTPUT_NAME bcbuf
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bcbuf PRIVATE BCBUF_SHARED_BUILD _GNU_SOURCE)
target_include_directories(bcbuf
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bcbuf_single_header INTERFACE)
target_include_directories(bcbuf_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_compile_definitions(bcbuf_single_header INTERFACE _GNU_SOURCE)

enable_testing()

add_executable(test_bcbuf_shared EXCLUDE_FROM_ALL tests/test_bcbuf.c)
target_compile_definitions(test_bcbuf_shared PRIVATE _GNU_SOURCE)
target_link_libraries(test_bcbuf_shared PRIVATE bcbuf)
add_test(NAME test_bcbuf_shared COMMAND test_bcbuf_shared)

add_executable(test_bcbuf_single_header EXCLUDE_FROM_ALL tests/test_bcbuf.c)
target_compile_definitions(test_bcbuf_single_header PRIVATE USE_SINGLE_HEADER _GNU_SOURCE)
target_link_libraries(test_bcbuf_single_header PRIVATE bcbuf_single_header)
add_test(NAME test_bcbuf_single_header COMMAND test_bcbuf_single_header)
