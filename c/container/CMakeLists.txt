cmake_minimum_required(VERSION 3.16)
project(bcont VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BCONT_SOURCES
    src/bcont_pmr.c
    src/bcont_vec.c
    src/bcont_list_deque.c
    src/bcont_assoc.c
)

# Compiled shared library target (outputs a single linkable libbcont.so)
add_library(bcont SHARED ${BCONT_SOURCES})
set_target_properties(bcont PROPERTIES
    OUTPUT_NAME bcont
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bcont PRIVATE BCONT_SHARED_BUILD)
target_include_directories(bcont
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bcont_single_header INTERFACE)
target_include_directories(bcont_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bcont_shared EXCLUDE_FROM_ALL tests/test_bcont.c)
target_link_libraries(test_bcont_shared PRIVATE bcont)
add_test(NAME test_bcont_shared COMMAND test_bcont_shared)

add_executable(test_bcont_single_header EXCLUDE_FROM_ALL tests/test_bcont.c)
target_compile_definitions(test_bcont_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bcont_single_header PRIVATE bcont_single_header)
add_test(NAME test_bcont_single_header COMMAND test_bcont_single_header)
