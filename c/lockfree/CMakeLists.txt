cmake_minimum_required(VERSION 3.16)
project(blf VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BLF_SOURCES
    src/blf_queues_stack.c
    src/blf_ring.c
)

# Compiled shared library target (outputs a single linkable libblf.so)
add_library(blf SHARED ${BLF_SOURCES})
set_target_properties(blf PROPERTIES
    OUTPUT_NAME blf
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(blf PRIVATE BLF_SHARED_BUILD)
target_include_directories(blf
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(blf_single_header INTERFACE)
target_include_directories(blf_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_blf_shared EXCLUDE_FROM_ALL tests/test_blf.c)
target_link_libraries(test_blf_shared PRIVATE blf Threads::Threads)
add_test(NAME test_blf_shared COMMAND test_blf_shared)

add_executable(test_blf_single_header EXCLUDE_FROM_ALL tests/test_blf.c)
target_compile_definitions(test_blf_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_blf_single_header PRIVATE blf_single_header Threads::Threads)
add_test(NAME test_blf_single_header COMMAND test_blf_single_header)
