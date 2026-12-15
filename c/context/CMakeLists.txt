cmake_minimum_required(VERSION 3.16)
project(bctx VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BCTX_SOURCES
    src/bctx_fcontext.c
    src/bctx_stack.c
    src/bctx_coro.c
)

# Compiled shared library target (outputs a single linkable libbctx.so)
add_library(bctx SHARED ${BCTX_SOURCES})
set_target_properties(bctx PROPERTIES
    OUTPUT_NAME bctx
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bctx PRIVATE BCTX_SHARED_BUILD)
target_include_directories(bctx
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bctx_single_header INTERFACE)
target_include_directories(bctx_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bctx_shared EXCLUDE_FROM_ALL tests/test_bctx.c)
target_link_libraries(test_bctx_shared PRIVATE bctx)
add_test(NAME test_bctx_shared COMMAND test_bctx_shared)

add_executable(test_bctx_single_header EXCLUDE_FROM_ALL tests/test_bctx.c)
target_compile_definitions(test_bctx_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bctx_single_header PRIVATE bctx_single_header)
add_test(NAME test_bctx_single_header COMMAND test_bctx_single_header)
