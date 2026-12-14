cmake_minimum_required(VERSION 3.16)
project(buuid VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BUUID_SOURCES
    src/buuid.c
)

# Compiled shared library target (outputs a single linkable libbuuid.so)
add_library(buuid SHARED ${BUUID_SOURCES})
set_target_properties(buuid PROPERTIES
    OUTPUT_NAME buuid
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(buuid PRIVATE BUUID_SHARED_BUILD)
target_include_directories(buuid
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(buuid_single_header INTERFACE)
target_include_directories(buuid_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_buuid_shared EXCLUDE_FROM_ALL tests/test_buuid.c)
target_link_libraries(test_buuid_shared PRIVATE buuid)
add_test(NAME test_buuid_shared COMMAND test_buuid_shared)

add_executable(test_buuid_single_header EXCLUDE_FROM_ALL tests/test_buuid.c)
target_compile_definitions(test_buuid_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_buuid_single_header PRIVATE buuid_single_header)
add_test(NAME test_buuid_single_header COMMAND test_buuid_single_header)
