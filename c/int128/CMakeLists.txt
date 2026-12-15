cmake_minimum_required(VERSION 3.16)
project(bi128 VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BI128_SOURCES
    src/bi128_arith.c
    src/bi128_bits_conv.c
)

# Compiled shared library target (outputs a single linkable libbi128.so)
add_library(bi128 SHARED ${BI128_SOURCES})
set_target_properties(bi128 PROPERTIES
    OUTPUT_NAME bi128
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bi128 PRIVATE BI128_SHARED_BUILD)
target_include_directories(bi128
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bi128 PUBLIC m)
endif()

# Single-header-only interface target
add_library(bi128_single_header INTERFACE)
target_include_directories(bi128_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bi128_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bi128_shared EXCLUDE_FROM_ALL tests/test_bi128.c)
target_link_libraries(test_bi128_shared PRIVATE bi128)
add_test(NAME test_bi128_shared COMMAND test_bi128_shared)

add_executable(test_bi128_single_header EXCLUDE_FROM_ALL tests/test_bi128.c)
target_compile_definitions(test_bi128_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bi128_single_header PRIVATE bi128_single_header)
add_test(NAME test_bi128_single_header COMMAND test_bi128_single_header)
