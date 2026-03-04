cmake_minimum_required(VERSION 3.20)
project(BaseClasses CXX)

file(GLOB_RECURSE SOURCES "*.cpp")
file(GLOB_RECURSE HEADERS "*.h")

add_library(BaseClasses STATIC ${SOURCES} ${HEADERS})
target_include_directories(BaseClasses PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Suppress MSVC warnings for legacy code (4996=deprecated, 4267/4244=narrowing, 4311/4302=ptr truncation)
# /Zc:strictStrings- is required because Windows SDK uuids.h assigns string literals to non-const CHAR*
target_compile_options(BaseClasses PRIVATE /wd4996 /wd4267 /wd4244 /wd4311 /wd4302 /Zc:strictStrings-)

# Set Unicode character set and enforce MSVC C++ standards
target_compile_definitions(BaseClasses PUBLIC UNICODE _UNICODE)
