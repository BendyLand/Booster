cmake_minimum_required(VERSION 3.16)
project(bipc VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BIPC_SOURCES
    src/bipc_shm.c
    src/bipc_sync.c
    src/bipc_managed.c
    src/bipc_mq.c
)

# Compiled shared library target (outputs a single linkable libbipc.so)
add_library(bipc SHARED ${BIPC_SOURCES})
set_target_properties(bipc PROPERTIES
    OUTPUT_NAME bipc
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bipc PRIVATE BIPC_SHARED_BUILD)
target_include_directories(bipc
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(bipc PUBLIC Threads::Threads)

# Single-header-only interface target
add_library(bipc_single_header INTERFACE)
target_include_directories(bipc_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_link_libraries(bipc_single_header INTERFACE Threads::Threads)

enable_testing()

add_executable(test_bipc_shared EXCLUDE_FROM_ALL tests/test_bipc.c)
target_link_libraries(test_bipc_shared PRIVATE bipc)
add_test(NAME test_bipc_shared COMMAND test_bipc_shared)

add_executable(test_bipc_single_header EXCLUDE_FROM_ALL tests/test_bipc.c)
target_compile_definitions(test_bipc_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bipc_single_header PRIVATE bipc_single_header)
add_test(NAME test_bipc_single_header COMMAND test_bipc_single_header)
