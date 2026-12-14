cmake_minimum_required(VERSION 3.16)
project(bgraph VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BGRAPH_SOURCES
    src/bgraph_repr.c
    src/bgraph_traverse.c
    src/bgraph_paths_mst.c
)

# Compiled shared library target (outputs a single linkable libbgraph.so)
add_library(bgraph SHARED ${BGRAPH_SOURCES})
set_target_properties(bgraph PROPERTIES
    OUTPUT_NAME bgraph
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bgraph PRIVATE BGRAPH_SHARED_BUILD)
target_include_directories(bgraph
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bgraph PUBLIC m)
endif()

# Single-header-only interface target
add_library(bgraph_single_header INTERFACE)
target_include_directories(bgraph_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bgraph_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bgraph_shared EXCLUDE_FROM_ALL tests/test_bgraph.c)
target_link_libraries(test_bgraph_shared PRIVATE bgraph)
add_test(NAME test_bgraph_shared COMMAND test_bgraph_shared)

add_executable(test_bgraph_single_header EXCLUDE_FROM_ALL tests/test_bgraph.c)
target_compile_definitions(test_bgraph_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bgraph_single_header PRIVATE bgraph_single_header)
add_test(NAME test_bgraph_single_header COMMAND test_bgraph_single_header)
