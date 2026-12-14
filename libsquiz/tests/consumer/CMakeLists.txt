# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.24)
project(libsquiz_consumer LANGUAGES CXX)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
find_package(libsquiz CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE squiz::squiz)
enable_testing()
add_test(NAME installed-api COMMAND consumer)
