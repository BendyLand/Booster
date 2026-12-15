cmake_minimum_required(VERSION 3.16)
project(bmqtt5 VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BMQTT5_SOURCES
    src/bmqtt5_primitives.c
    src/bmqtt5_packets.c
    src/bmqtt5_session.c
)

# Compiled shared library target (outputs a single linkable libbmqtt5.so)
add_library(bmqtt5 SHARED ${BMQTT5_SOURCES})
set_target_properties(bmqtt5 PROPERTIES
    OUTPUT_NAME bmqtt5
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(bmqtt5 PRIVATE BMQTT5_SHARED_BUILD)
target_include_directories(bmqtt5
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Single-header-only interface target
add_library(bmqtt5_single_header INTERFACE)
target_include_directories(bmqtt5_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)

enable_testing()

add_executable(test_bmqtt5_shared EXCLUDE_FROM_ALL tests/test_bmqtt5.c)
target_link_libraries(test_bmqtt5_shared PRIVATE bmqtt5)
add_test(NAME test_bmqtt5_shared COMMAND test_bmqtt5_shared)

add_executable(test_bmqtt5_single_header EXCLUDE_FROM_ALL tests/test_bmqtt5.c)
target_compile_definitions(test_bmqtt5_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_bmqtt5_single_header PRIVATE bmqtt5_single_header)
add_test(NAME test_bmqtt5_single_header COMMAND test_bmqtt5_single_header)
