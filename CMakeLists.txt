cmake_minimum_required(VERSION 4.3.1)
project(8080Emulator C)

set(CMAKE_C_STANDARD 11)

add_executable(8080Emulator main.c
        main.c)

add_subdirectory(vendored/SDL EXCLUDE_FROM_ALL)
target_link_libraries(8080Emulator PRIVATE SDL3::SDL3)

# Copy SDL3.dll next to the exe so it can be found at runtime
add_custom_command(TARGET 8080Emulator POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:8080Emulator>)