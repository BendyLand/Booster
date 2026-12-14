cmake_minimum_required(VERSION 3.16)
project(bjson VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BJSON_SOURCES
    src/bjson_dom.c
    src/bjson_parser.c
    src/bjson_serialize_ptr.c
)

# Compiled shared library target (outputs a single linkable libbjson.so)
add_library(bjson SHARED ${BJSON_SOURCES})
set_target_properties(bjson PROPERTIES
    OUTPUT_NAME bjson
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bjson PRIVATE BJSON_SHARED_BUILD)
target_include_directories(bjson
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bjson PUBLIC m)
endif()

# Single-header-only interface target
add_library(bjson_single_header INTERFACE)
target_include_directories(bjson_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bjson_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bjson_shared EXCLUDE_FROM_ALL tests/test_bjson.c)
target_link_libraries(test_bjson_shared PRIVATE bjson)
add_test(NAME test_bjson_shared COMMAND test_bjson_shared)

add_executable(test_bjson_single_header EXCLUDE_FROM_ALL tests/test_bjson.c)
target_compile_definitions(test_bjson_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bjson_single_header PRIVATE bjson_single_header)
add_test(NAME test_bjson_single_header COMMAND test_bjson_single_header)
