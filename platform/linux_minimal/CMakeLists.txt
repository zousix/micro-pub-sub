cmake_minimum_required(VERSION 3.16)

project(micro_linux_minimal LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(linux_minimal main.c)

target_compile_options(linux_minimal PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
)
