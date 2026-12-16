cmake_minimum_required(VERSION 3.16)
project(cubemars_can_driver C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(cubemars_ak10 STATIC
    src/can_socket.c
    src/cubemars_ak10.c
)

target_include_directories(cubemars_ak10 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

add_executable(telemetry_monitor examples/telemetry_monitor.c)
target_link_libraries(telemetry_monitor PRIVATE cubemars_ak10 m)

add_executable(bench_command examples/bench_command.c)
target_link_libraries(bench_command PRIVATE cubemars_ak10 m)

add_executable(system_selftest tests/system_selftest.c)
target_link_libraries(system_selftest PRIVATE cubemars_ak10 m)