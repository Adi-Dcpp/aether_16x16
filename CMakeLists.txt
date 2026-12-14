cmake_minimum_required(VERSION 3.16)
project(AETHER_16 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 REQUIRED COMPONENTS Core Quick)

add_library(aether_core
    src/cpu.cpp
    src/memory.cpp
    src/aex_loader.cpp
    src/assembler.cpp
)
target_include_directories(aether_core PUBLIC include)
target_compile_options(aether_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(aether_cli
    app/cli_main.cpp
)
target_link_libraries(aether_cli PRIVATE aether_core Qt6::Core Qt6::Quick)