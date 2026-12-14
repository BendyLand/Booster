cmake_minimum_required(VERSION 3.16)
project(bendian VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BENDIAN_SOURCES
    src/bendian.c
)

# Compiled shared library target (outputs a single linkable libbendian.so)
add_library(bendian SHARED ${BENDIAN_SOURCES})
set_target_properties(bendian PROPERTIES
    OUTPUT_NAME bendian
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bendian PRIVATE BENDIAN_SHARED_BUILD)
target_include_directories(bendian
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bendian_single_header INTERFACE)
target_include_directories(bendian_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bendian_shared EXCLUDE_FROM_ALL tests/test_bendian.c)
target_link_libraries(test_bendian_shared PRIVATE bendian)
add_test(NAME test_bendian_shared COMMAND test_bendian_shared)

add_executable(test_bendian_single_header EXCLUDE_FROM_ALL tests/test_bendian.c)
target_compile_definitions(test_bendian_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bendian_single_header PRIVATE bendian_single_header)
add_test(NAME test_bendian_single_header COMMAND test_bendian_single_header)
