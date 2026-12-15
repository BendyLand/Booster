cmake_minimum_required(VERSION 3.16)
project(bmp VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BMP_SOURCES
    src/bmp_core.c
    src/bmp_arith.c
    src/bmp_numtheory_io.c
)

# Compiled shared library target (outputs a single linkable libbmp.so)
add_library(bmp SHARED ${BMP_SOURCES})
set_target_properties(bmp PROPERTIES
    OUTPUT_NAME bmp
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bmp PRIVATE BMP_SHARED_BUILD)
target_include_directories(bmp
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bmp PUBLIC m)
endif()

# Single-header-only interface target
add_library(bmp_single_header INTERFACE)
target_include_directories(bmp_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bmp_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bmp_shared EXCLUDE_FROM_ALL tests/test_bmp.c)
target_link_libraries(test_bmp_shared PRIVATE bmp)
add_test(NAME test_bmp_shared COMMAND test_bmp_shared)

add_executable(test_bmp_single_header EXCLUDE_FROM_ALL tests/test_bmp.c)
target_compile_definitions(test_bmp_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bmp_single_header PRIVATE bmp_single_header)
add_test(NAME test_bmp_single_header COMMAND test_bmp_single_header)
