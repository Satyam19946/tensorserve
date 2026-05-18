cmake_minimum_required(VERSION 3.20)
project(tensorserve VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Export compile commands for clangd/LSP tooling
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---------------------------------------------------------------------------
# Compiler flags
# ---------------------------------------------------------------------------
add_compile_options(
    -Wall
    -Wextra
    -Wpedantic
    -Wno-unused-parameter
)

# Release: maximize throughput — this is an inference server
add_compile_options($<$<CONFIG:Release>:-O3>)
add_compile_options($<$<CONFIG:Release>:-march=native>)
add_compile_options($<$<CONFIG:Release>:-DNDEBUG>)

# Debug: catch memory bugs early with AddressSanitizer + UBSan
add_compile_options($<$<CONFIG:Debug>:-O0>)
add_compile_options($<$<CONFIG:Debug>:-g3>)
add_compile_options($<$<CONFIG:Debug>:-fsanitize=address,undefined>)
add_link_options($<$<CONFIG:Debug>:-fsanitize=address,undefined>)

# ---------------------------------------------------------------------------
# Core library — all server logic lives here, main.cpp links against it
# ---------------------------------------------------------------------------
add_library(tensorserve_core STATIC
    src/core/event_loop.cpp
)

target_include_directories(tensorserve_core PUBLIC
    ${CMAKE_SOURCE_DIR}/include
)

# ---------------------------------------------------------------------------
# Main server executable
# ---------------------------------------------------------------------------
add_executable(tensorserve src/main.cpp)
target_link_libraries(tensorserve PRIVATE tensorserve_core)
