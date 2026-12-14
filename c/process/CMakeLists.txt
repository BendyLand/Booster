cmake_minimum_required(VERSION 3.16)
project(bproc VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BPROC_SOURCES
    src/bproc_env.c
    src/bproc_pipe.c
    src/bproc_process.c
)

# Compiled shared library target (outputs a single linkable libbproc.so)
add_library(bproc SHARED ${BPROC_SOURCES})
set_target_properties(bproc PROPERTIES
    OUTPUT_NAME bproc
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bproc PRIVATE BPROC_SHARED_BUILD)
target_include_directories(bproc
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bproc_single_header INTERFACE)
target_include_directories(bproc_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bproc_shared EXCLUDE_FROM_ALL tests/test_bproc.c)
target_link_libraries(test_bproc_shared PRIVATE bproc)
add_test(NAME test_bproc_shared COMMAND test_bproc_shared)

add_executable(test_bproc_single_header EXCLUDE_FROM_ALL tests/test_bproc.c)
target_compile_definitions(test_bproc_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bproc_single_header PRIVATE bproc_single_header)
add_test(NAME test_bproc_single_header COMMAND test_bproc_single_header)
