cmake_minimum_required(VERSION 3.25)
project(NekoCamDriver VERSION 1.0.0 LANGUAGES CXX C)

# Require C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Export compile commands for Clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Use MSVC multithreaded static runtime (/MT)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)

# 1. Google Test
enable_testing()
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/03597a01ee50ed33e9dfd640b249b4be3799d395.zip
)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE) # Ensures GTest uses STATIC CRT (/MT)
FetchContent_MakeAvailable(googletest)

# 2. libyuv
FetchContent_Declare(
  libyuv
  GIT_REPOSITORY https://chromium.googlesource.com/libyuv/libyuv
  GIT_TAG        main
)
FetchContent_MakeAvailable(libyuv)

# 3. DirectShow BaseClasses
add_subdirectory(third_party/baseclasses)

# Add source subdirectories
add_subdirectory(src)
add_subdirectory(tests)
