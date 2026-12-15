cmake_minimum_required(VERSION 3.16)
project(bcharconv VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BCHARCONV_SOURCES
    src/bcharconv_tables.c
    src/bcharconv_int.c
    src/bcharconv_float_to.c
    src/bcharconv_float_from.c
)

# Compiled shared library target (outputs a single linkable libbcharconv.so)
add_library(bcharconv SHARED ${BCHARCONV_SOURCES})
set_target_properties(bcharconv PROPERTIES
    OUTPUT_NAME bcharconv
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bcharconv PRIVATE BCHARCONV_SHARED_BUILD)
target_include_directories(bcharconv
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bcharconv PUBLIC m)
endif()

# Single-header-only interface target
add_library(bcharconv_single_header INTERFACE)
target_include_directories(bcharconv_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(bcharconv_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_bcharconv_shared EXCLUDE_FROM_ALL tests/test_bcharconv.c)
target_link_libraries(test_bcharconv_shared PRIVATE bcharconv)
add_test(NAME test_bcharconv_shared COMMAND test_bcharconv_shared)

add_executable(test_bcharconv_single_header EXCLUDE_FROM_ALL tests/test_bcharconv.c)
target_compile_definitions(test_bcharconv_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bcharconv_single_header PRIVATE bcharconv_single_header)
add_test(NAME test_bcharconv_single_header COMMAND test_bcharconv_single_header)
