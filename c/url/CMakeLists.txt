cmake_minimum_required(VERSION 3.16)
project(burl VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BURL_SOURCES
    src/burl.c
)

# Compiled shared library target (outputs a single linkable libburl.so)
add_library(burl SHARED ${BURL_SOURCES})
set_target_properties(burl PROPERTIES
    OUTPUT_NAME burl
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(burl PRIVATE BURL_SHARED_BUILD)
target_include_directories(burl
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(burl_single_header INTERFACE)
target_include_directories(burl_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_burl_shared EXCLUDE_FROM_ALL tests/test_burl.c)
target_link_libraries(test_burl_shared PRIVATE burl)
add_test(NAME test_burl_shared COMMAND test_burl_shared)

add_executable(test_burl_single_header EXCLUDE_FROM_ALL tests/test_burl.c)
target_compile_definitions(test_burl_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_burl_single_header PRIVATE burl_single_header)
add_test(NAME test_burl_single_header COMMAND test_burl_single_header)
