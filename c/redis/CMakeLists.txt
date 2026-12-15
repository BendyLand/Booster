cmake_minimum_required(VERSION 3.16)
project(bredis VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BREDIS_SOURCES
    src/bredis_parser.c
    src/bredis_session.c
)

# Compiled shared library target (outputs a single linkable libbredis.so)
add_library(bredis SHARED ${BREDIS_SOURCES})
set_target_properties(bredis PROPERTIES
    OUTPUT_NAME bredis
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bredis PRIVATE BREDIS_SHARED_BUILD)
target_include_directories(bredis
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bredis_single_header INTERFACE)
target_include_directories(bredis_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bredis_shared EXCLUDE_FROM_ALL tests/test_bredis.c)
target_link_libraries(test_bredis_shared PRIVATE bredis)
add_test(NAME test_bredis_shared COMMAND test_bredis_shared)

add_executable(test_bredis_single_header EXCLUDE_FROM_ALL tests/test_bredis.c)
target_compile_definitions(test_bredis_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bredis_single_header PRIVATE bredis_single_header)
add_test(NAME test_bredis_single_header COMMAND test_bredis_single_header)
