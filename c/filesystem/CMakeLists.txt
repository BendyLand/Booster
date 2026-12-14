cmake_minimum_required(VERSION 3.16)
project(bfs VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BFS_SOURCES
    src/bfs_path.c
    src/bfs_ops.c
    src/bfs_dir.c
)

# Compiled shared library target (outputs a single linkable libbfs.so)
add_library(bfs SHARED ${BFS_SOURCES})
set_target_properties(bfs PROPERTIES
    OUTPUT_NAME bfs
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bfs PRIVATE BFS_SHARED_BUILD)
target_include_directories(bfs
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bfs_single_header INTERFACE)
target_include_directories(bfs_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bfs_shared EXCLUDE_FROM_ALL tests/test_bfs.c)
target_link_libraries(test_bfs_shared PRIVATE bfs)
add_test(NAME test_bfs_shared COMMAND test_bfs_shared)

add_executable(test_bfs_single_header EXCLUDE_FROM_ALL tests/test_bfs.c)
target_compile_definitions(test_bfs_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bfs_single_header PRIVATE bfs_single_header)
add_test(NAME test_bfs_single_header COMMAND test_bfs_single_header)
