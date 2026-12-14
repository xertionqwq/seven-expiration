cmake_minimum_required(VERSION 3.16)
project(day06_embedded_linux LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra -Wpedantic)

add_executable(protocol_selftest src/protocol_selftest.cpp)
target_include_directories(protocol_selftest PRIVATE src)

add_executable(virtual_device_sim src/virtual_device_sim.cpp)
target_include_directories(virtual_device_sim PRIVATE src)

add_executable(device_manager_svc src/device_manager_svc.cpp)
target_include_directories(device_manager_svc PRIVATE src)

add_executable(devctl src/devctl.cpp)
target_include_directories(devctl PRIVATE src)
