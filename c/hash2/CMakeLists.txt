cmake_minimum_required(VERSION 3.16)
project(bhash2 VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BHASH2_SOURCES
    src/bhash2_fast.c
    src/bhash2_crypto.c
    src/bhash2_append.c
)

# Compiled shared library target (outputs a single linkable libbhash2.so)
add_library(bhash2 SHARED ${BHASH2_SOURCES})
set_target_properties(bhash2 PROPERTIES
    OUTPUT_NAME bhash2
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bhash2 PRIVATE BHASH2_SHARED_BUILD)
target_include_directories(bhash2
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bhash2_single_header INTERFACE)
target_include_directories(bhash2_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bhash2_shared EXCLUDE_FROM_ALL tests/test_bhash2.c)
target_link_libraries(test_bhash2_shared PRIVATE bhash2)
add_test(NAME test_bhash2_shared COMMAND test_bhash2_shared)

add_executable(test_bhash2_single_header EXCLUDE_FROM_ALL tests/test_bhash2.c)
target_compile_definitions(test_bhash2_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bhash2_single_header PRIVATE bhash2_single_header)
add_test(NAME test_bhash2_single_header COMMAND test_bhash2_single_header)
