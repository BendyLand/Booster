cmake_minimum_required(VERSION 3.16)
project(bunord VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BUNORD_SOURCES
    src/bunord_hash.c
    src/bunord_flat.c
    src/bunord_node.c
    src/bunord_concurrent.c
)

# Compiled shared library target (outputs a single linkable libbunord.so)
add_library(bunord SHARED ${BUNORD_SOURCES})
set_target_properties(bunord PROPERTIES
    OUTPUT_NAME bunord
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bunord PRIVATE BUNORD_SHARED_BUILD)
target_include_directories(bunord
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(bunord PUBLIC Threads::Threads)

# Single-header-only interface target
add_library(bunord_single_header INTERFACE)
target_include_directories(bunord_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_link_libraries(bunord_single_header INTERFACE Threads::Threads)

enable_testing()

add_executable(test_bunord_shared EXCLUDE_FROM_ALL tests/test_bunord.c)
target_link_libraries(test_bunord_shared PRIVATE bunord)
add_test(NAME test_bunord_shared COMMAND test_bunord_shared)

add_executable(test_bunord_single_header EXCLUDE_FROM_ALL tests/test_bunord.c)
target_compile_definitions(test_bunord_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bunord_single_header PRIVATE bunord_single_header)
add_test(NAME test_bunord_single_header COMMAND test_bunord_single_header)
