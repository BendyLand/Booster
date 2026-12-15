cmake_minimum_required(VERSION 3.16)
project(bdll VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BDLL_SOURCES
    src/bdll_location.c
    src/bdll_lib.c
)

# Compiled shared library target (outputs a single linkable libbdll.so)
add_library(bdll SHARED ${BDLL_SOURCES})
set_target_properties(bdll PROPERTIES
    OUTPUT_NAME bdll
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bdll PRIVATE BDLL_SHARED_BUILD _GNU_SOURCE)
target_include_directories(bdll
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(bdll PUBLIC ${CMAKE_DL_LIBS})
endif()

# Single-header-only interface target
add_library(bdll_single_header INTERFACE)
target_include_directories(bdll_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_compile_definitions(bdll_single_header INTERFACE _GNU_SOURCE)
if(UNIX)
    target_link_libraries(bdll_single_header INTERFACE ${CMAKE_DL_LIBS})
endif()

enable_testing()

add_executable(test_bdll_shared EXCLUDE_FROM_ALL tests/test_bdll.c)
set_target_properties(test_bdll_shared PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(test_bdll_shared PRIVATE _GNU_SOURCE)
target_link_libraries(test_bdll_shared PRIVATE bdll)
add_test(NAME test_bdll_shared COMMAND test_bdll_shared)

add_executable(test_bdll_single_header EXCLUDE_FROM_ALL tests/test_bdll.c)
set_target_properties(test_bdll_single_header PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(test_bdll_single_header PRIVATE USE_SINGLE_HEADER _GNU_SOURCE)
target_link_libraries(test_bdll_single_header PRIVATE bdll_single_header)
add_test(NAME test_bdll_single_header COMMAND test_bdll_single_header)
