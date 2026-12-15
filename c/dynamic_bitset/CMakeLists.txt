cmake_minimum_required(VERSION 3.16)
project(bdbitset VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BDBITSET_SOURCES
    src/bdbitset_core.c
    src/bdbitset_ops.c
)

# Compiled shared library target (outputs a single linkable libbdbitset.so)
add_library(bdbitset SHARED ${BDBITSET_SOURCES})
set_target_properties(bdbitset PROPERTIES
    OUTPUT_NAME bdbitset
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bdbitset PRIVATE BDBITSET_SHARED_BUILD)
target_include_directories(bdbitset
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bdbitset PUBLIC m)
endif()

# Single-header-only interface target
add_library(bdbitset_single_header INTERFACE)
target_include_directories(bdbitset_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bdbitset_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bdbitset_shared EXCLUDE_FROM_ALL tests/test_bdbitset.c)
target_link_libraries(test_bdbitset_shared PRIVATE bdbitset)
add_test(NAME test_bdbitset_shared COMMAND test_bdbitset_shared)

add_executable(test_bdbitset_single_header EXCLUDE_FROM_ALL tests/test_bdbitset.c)
target_compile_definitions(test_bdbitset_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bdbitset_single_header PRIVATE bdbitset_single_header)
add_test(NAME test_bdbitset_single_header COMMAND test_bdbitset_single_header)
