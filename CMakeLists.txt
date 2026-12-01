cmake_minimum_required(VERSION 4.4)
project(8080Emulator C)

set(CMAKE_C_STANDARD 11)

add_executable(8080Emulator main.c)

find_package(SDL3 REQUIRED CONFIG)
target_link_libraries(8080Emulator PRIVATE SDL3::SDL3)