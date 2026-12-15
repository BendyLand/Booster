cmake_minimum_required(VERSION 3.16)
project(bstack VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BSTACK_SOURCES
    src/bstack_capture.c
    src/bstack_resolve.c
    src/bstack_safedump.c
)

# Compiled shared library target (outputs a single linkable libbstack.so)
add_library(bstack SHARED ${BSTACK_SOURCES})
set_target_properties(bstack PROPERTIES
    OUTPUT_NAME bstack
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bstack PRIVATE BSTACK_SHARED_BUILD _GNU_SOURCE)
target_include_directories(bstack
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bstack PUBLIC ${CMAKE_DL_LIBS})
endif()

# Single-header-only interface target
add_library(bstack_single_header INTERFACE)
target_include_directories(bstack_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_compile_definitions(bstack_single_header INTERFACE _GNU_SOURCE)
if(UNIX)
    target_link_libraries(bstack_single_header INTERFACE ${CMAKE_DL_LIBS})
endif()

enable_testing()

add_executable(test_bstack_shared EXCLUDE_FROM_ALL tests/test_bstack.c)
set_target_properties(test_bstack_shared PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(test_bstack_shared PRIVATE _GNU_SOURCE)
target_link_libraries(test_bstack_shared PRIVATE bstack)
add_test(NAME test_bstack_shared COMMAND test_bstack_shared)

add_executable(test_bstack_single_header EXCLUDE_FROM_ALL tests/test_bstack.c)
set_target_properties(test_bstack_single_header PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(test_bstack_single_header PRIVATE USE_SINGLE_HEADER _GNU_SOURCE)
target_link_libraries(test_bstack_single_header PRIVATE bstack_single_header)
add_test(NAME test_bstack_single_header COMMAND test_bstack_single_header)
