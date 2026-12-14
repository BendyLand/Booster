cmake_minimum_required(VERSION 3.16)
project(bpo VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BPO_SOURCES
    src/bpo_desc.c
    src/bpo_vm.c
    src/bpo_parsers.c
)

# Compiled shared library target (outputs a single linkable libbpo.so)
add_library(bpo SHARED ${BPO_SOURCES})
set_target_properties(bpo PROPERTIES
    OUTPUT_NAME bpo
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bpo PRIVATE BPO_SHARED_BUILD)
target_include_directories(bpo
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bpo_single_header INTERFACE)
target_include_directories(bpo_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bpo_shared EXCLUDE_FROM_ALL tests/test_bpo.c)
target_link_libraries(test_bpo_shared PRIVATE bpo)
add_test(NAME test_bpo_shared COMMAND test_bpo_shared)

add_executable(test_bpo_single_header EXCLUDE_FROM_ALL tests/test_bpo.c)
target_compile_definitions(test_bpo_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bpo_single_header PRIVATE bpo_single_header)
add_test(NAME test_bpo_single_header COMMAND test_bpo_single_header)
