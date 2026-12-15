cmake_minimum_required(VERSION 3.16)
project(bqvm VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BQVM_SOURCES
    src/bqvm_vec.c
    src/bqvm_mat.c
    src/bqvm_quat.c
)

# Compiled shared library target (outputs a single linkable libbqvm.so)
add_library(bqvm SHARED ${BQVM_SOURCES})
set_target_properties(bqvm PROPERTIES
    OUTPUT_NAME bqvm
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bqvm PRIVATE BQVM_SHARED_BUILD)
target_include_directories(bqvm
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bqvm PUBLIC m)
endif()

# Single-header-only interface target
add_library(bqvm_single_header INTERFACE)
target_include_directories(bqvm_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bqvm_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bqvm_shared EXCLUDE_FROM_ALL tests/test_bqvm.c)
target_link_libraries(test_bqvm_shared PRIVATE bqvm)
add_test(NAME test_bqvm_shared COMMAND test_bqvm_shared)

add_executable(test_bqvm_single_header EXCLUDE_FROM_ALL tests/test_bqvm.c)
target_compile_definitions(test_bqvm_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bqvm_single_header PRIVATE bqvm_single_header)
add_test(NAME test_bqvm_single_header COMMAND test_bqvm_single_header)
