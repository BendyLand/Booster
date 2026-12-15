cmake_minimum_required(VERSION 3.16)
project(bfiber VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BFIBER_SOURCES
    src/bfiber_ctx.c
    src/bfiber_sched.c
    src/bfiber_sync.c
)

# Compiled shared library target (outputs a single linkable libbfiber.so)
add_library(bfiber SHARED ${BFIBER_SOURCES})
set_target_properties(bfiber PROPERTIES
    OUTPUT_NAME bfiber
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bfiber PRIVATE BFIBER_SHARED_BUILD)
target_include_directories(bfiber
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bfiber_single_header INTERFACE)
target_include_directories(bfiber_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bfiber_shared EXCLUDE_FROM_ALL tests/test_bfiber.c)
target_link_libraries(test_bfiber_shared PRIVATE bfiber)
add_test(NAME test_bfiber_shared COMMAND test_bfiber_shared)

add_executable(test_bfiber_single_header EXCLUDE_FROM_ALL tests/test_bfiber.c)
target_compile_definitions(test_bfiber_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bfiber_single_header PRIVATE bfiber_single_header)
add_test(NAME test_bfiber_single_header COMMAND test_bfiber_single_header)
