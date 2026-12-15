cmake_minimum_required(VERSION 3.16)
project(blog VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(BLOG_SOURCES
    src/blog_core.c
    src/blog_async.c
    src/blog_format.c
    src/blog_sinks.c
)

# Compiled shared library target (outputs a single linkable libblog.so)
add_library(blog SHARED ${BLOG_SOURCES})
set_target_properties(blog PROPERTIES
    OUTPUT_NAME blog
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(blog PRIVATE BLOG_SHARED_BUILD)
target_include_directories(blog
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(blog PUBLIC Threads::Threads)

# Single-header-only interface target
add_library(blog_single_header INTERFACE)
target_include_directories(blog_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
target_link_libraries(blog_single_header INTERFACE Threads::Threads)

enable_testing()

add_executable(test_blog_shared EXCLUDE_FROM_ALL tests/test_blog.c)
target_link_libraries(test_blog_shared PRIVATE blog)
add_test(NAME test_blog_shared COMMAND test_blog_shared)

add_executable(test_blog_single_header EXCLUDE_FROM_ALL tests/test_blog.c)
target_compile_definitions(test_blog_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_blog_single_header PRIVATE blog_single_header)
add_test(NAME test_blog_single_header COMMAND test_blog_single_header)
