cmake_minimum_required(VERSION 3.16)
project(bdt VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BDT_SOURCES
    src/bdt.c
)

# Compiled shared library target (outputs a single linkable libbdt.so)
add_library(bdt SHARED ${BDT_SOURCES})
set_target_properties(bdt PROPERTIES
    OUTPUT_NAME bdt
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bdt PRIVATE BDT_SHARED_BUILD)
target_include_directories(bdt
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bdt_single_header INTERFACE)
target_include_directories(bdt_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bdt_shared EXCLUDE_FROM_ALL tests/test_bdt.c)
target_link_libraries(test_bdt_shared PRIVATE bdt)
add_test(NAME test_bdt_shared COMMAND test_bdt_shared)

add_executable(test_bdt_single_header EXCLUDE_FROM_ALL tests/test_bdt.c)
target_compile_definitions(test_bdt_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bdt_single_header PRIVATE bdt_single_header)
add_test(NAME test_bdt_single_header COMMAND test_bdt_single_header)
