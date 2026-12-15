cmake_minimum_required(VERSION 3.16)
project(bgeom VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BGEOM_SOURCES
    src/bgeom_prim_poly.c
    src/bgeom_boolean.c
    src/bgeom_rtree.c
)

# Compiled shared library target (outputs a single linkable libbgeom.so)
add_library(bgeom SHARED ${BGEOM_SOURCES})
set_target_properties(bgeom PROPERTIES
    OUTPUT_NAME bgeom
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bgeom PRIVATE BGEOM_SHARED_BUILD)
target_include_directories(bgeom
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bgeom PUBLIC m)
endif()

# Single-header-only interface target
add_library(bgeom_single_header INTERFACE)
target_include_directories(bgeom_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bgeom_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bgeom_shared EXCLUDE_FROM_ALL tests/test_bgeom.c)
target_link_libraries(test_bgeom_shared PRIVATE bgeom)
add_test(NAME test_bgeom_shared COMMAND test_bgeom_shared)

add_executable(test_bgeom_single_header EXCLUDE_FROM_ALL tests/test_bgeom.c)
target_compile_definitions(test_bgeom_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bgeom_single_header PRIVATE bgeom_single_header)
add_test(NAME test_bgeom_single_header COMMAND test_bgeom_single_header)
