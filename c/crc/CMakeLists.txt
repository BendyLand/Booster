cmake_minimum_required(VERSION 3.16)
project(bcrc VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BCRC_SOURCES
    src/bcrc.c
)

# Compiled shared library target (outputs a single linkable libbcrc.so)
add_library(bcrc SHARED ${BCRC_SOURCES})
set_target_properties(bcrc PROPERTIES
    OUTPUT_NAME bcrc
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bcrc PRIVATE BCRC_SHARED_BUILD)
target_include_directories(bcrc
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bcrc_single_header INTERFACE)
target_include_directories(bcrc_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bcrc_shared EXCLUDE_FROM_ALL tests/test_bcrc.c)
target_link_libraries(test_bcrc_shared PRIVATE bcrc)
add_test(NAME test_bcrc_shared COMMAND test_bcrc_shared)

add_executable(test_bcrc_single_header EXCLUDE_FROM_ALL tests/test_bcrc.c)
target_compile_definitions(test_bcrc_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bcrc_single_header PRIVATE bcrc_single_header)
add_test(NAME test_bcrc_single_header COMMAND test_bcrc_single_header)
