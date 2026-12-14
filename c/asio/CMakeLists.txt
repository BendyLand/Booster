cmake_minimum_required(VERSION 3.16)
project(basio VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BASIO_SOURCES
    src/basio_reactor.c
    src/basio_net.c
    src/basio_concurrency.c
)

# Compiled shared library target (outputs a single linkable libbasio.so)
add_library(basio SHARED ${BASIO_SOURCES})
set_target_properties(basio PROPERTIES
    OUTPUT_NAME basio
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(basio PRIVATE BASIO_SHARED_BUILD)
target_include_directories(basio
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(basio PUBLIC Threads::Threads)

# Single-header-only interface target
add_library(basio_single_header INTERFACE)
target_include_directories(basio_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_link_libraries(basio_single_header INTERFACE Threads::Threads)

enable_testing()

add_executable(test_basio_shared EXCLUDE_FROM_ALL tests/test_basio.c)
target_link_libraries(test_basio_shared PRIVATE basio)
add_test(NAME test_basio_shared COMMAND test_basio_shared)

add_executable(test_basio_single_header EXCLUDE_FROM_ALL tests/test_basio.c)
target_compile_definitions(test_basio_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_basio_single_header PRIVATE basio_single_header)
add_test(NAME test_basio_single_header COMMAND test_basio_single_header)
