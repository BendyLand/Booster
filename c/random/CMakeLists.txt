cmake_minimum_required(VERSION 3.16)
project(brand VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(BRAND_SOURCES
    src/brand.c
)

# Compiled shared library target (outputs a single linkable libbrand.so)
add_library(brand SHARED ${BRAND_SOURCES})
set_target_properties(brand PROPERTIES
    OUTPUT_NAME brand
    C_VISIBILITY_PRESET hidden
)
target_compile_definitions(brand PRIVATE BRAND_SHARED_BUILD)
target_include_directories(brand
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(UNIX)
    target_link_libraries(brand PUBLIC m)
endif()

# Single-header-only interface target
add_library(brand_single_header INTERFACE)
target_include_directories(brand_single_header
    INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/single_header>
)
if(UNIX)
    target_link_libraries(brand_single_header INTERFACE m)
endif()

enable_testing()

add_executable(test_brand_shared EXCLUDE_FROM_ALL tests/test_brand.c)
target_link_libraries(test_brand_shared PRIVATE brand)
add_test(NAME test_brand_shared COMMAND test_brand_shared)

add_executable(test_brand_single_header EXCLUDE_FROM_ALL tests/test_brand.c)
target_compile_definitions(test_brand_single_header PRIVATE USE_SINGLE_HEADER)
target_link_libraries(test_brand_single_header PRIVATE brand_single_header)
add_test(NAME test_brand_single_header COMMAND test_brand_single_header)
