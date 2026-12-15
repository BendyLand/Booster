cmake_minimum_required(VERSION 3.16)
project(bsort VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BSORT_SOURCES
    src/bsort_common.c
    src/bsort_pdqsort.c
    src/bsort_spreadsort.c
    src/bsort_parallel.c
)

# Compiled shared library target (outputs a single linkable libbsort.so)
add_library(bsort SHARED ${BSORT_SOURCES})
set_target_properties(bsort PROPERTIES
    OUTPUT_NAME bsort
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bsort PRIVATE BSORT_SHARED_BUILD)
target_include_directories(bsort
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(bsort PUBLIC Threads::Threads)

# Single-header-only interface target
add_library(bsort_single_header INTERFACE)
target_include_directories(bsort_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_link_libraries(bsort_single_header INTERFACE Threads::Threads)

enable_testing()

add_executable(test_bsort_shared EXCLUDE_FROM_ALL tests/test_bsort.c)
target_link_libraries(test_bsort_shared PRIVATE bsort)
add_test(NAME test_bsort_shared COMMAND test_bsort_shared)

add_executable(test_bsort_single_header EXCLUDE_FROM_ALL tests/test_bsort.c)
target_compile_definitions(test_bsort_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bsort_single_header PRIVATE bsort_single_header)
add_test(NAME test_bsort_single_header COMMAND test_bsort_single_header)
