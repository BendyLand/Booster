cmake_minimum_required(VERSION 3.16)
project(bregex VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BREGEX_SOURCES
    src/bregex_compile.c
    src/bregex_match.c
    src/bregex_replace.c
    src/bregex_posix.c
)

# Compiled shared library target (outputs a single linkable libbregex.so)
add_library(bregex SHARED ${BREGEX_SOURCES})
set_target_properties(bregex PROPERTIES
    OUTPUT_NAME bregex
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bregex PRIVATE BREGEX_SHARED_BUILD)
target_include_directories(bregex
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bregex_single_header INTERFACE)
target_include_directories(bregex_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bregex_shared EXCLUDE_FROM_ALL tests/test_bregex.c)
target_link_libraries(test_bregex_shared PRIVATE bregex)
add_test(NAME test_bregex_shared COMMAND test_bregex_shared)

add_executable(test_bregex_single_header EXCLUDE_FROM_ALL tests/test_bregex.c)
target_compile_definitions(test_bregex_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bregex_single_header PRIVATE bregex_single_header)
add_test(NAME test_bregex_single_header COMMAND test_bregex_single_header)
