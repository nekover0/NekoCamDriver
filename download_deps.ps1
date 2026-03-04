$ErrorActionPreference = "Stop"

Write-Host "Downloading DirectShow BaseClasses..."
if (!(Test-Path "third_party/baseclasses")) {
    git clone --filter=blob:none --sparse https://github.com/microsoft/Windows-classic-samples.git third_party/Windows-classic-samples
    Push-Location third_party/Windows-classic-samples
    git sparse-checkout set Samples/Win7Samples/multimedia/directshow/baseclasses
    Pop-Location
    Move-Item -Path "third_party/Windows-classic-samples/Samples/Win7Samples/multimedia/directshow/baseclasses" -Destination "third_party/baseclasses"
    Remove-Item -Recurse -Force "third_party/Windows-classic-samples"
}

Write-Host "Creating CMakeLists.txt for BaseClasses..."
$baseclass_cmake = @"
cmake_minimum_required(VERSION 3.20)
project(BaseClasses CXX)

file(GLOB_RECURSE SOURCES "*.cpp")
file(GLOB_RECURSE HEADERS "*.h")

add_library(BaseClasses STATIC `$`{SOURCES} `$`{HEADERS})
target_include_directories(BaseClasses PUBLIC `$`{CMAKE_CURRENT_SOURCE_DIR})

# Suppress MSVC warnings for legacy code
target_compile_options(BaseClasses PRIVATE /wd4996 /wd4267 /wd4244 /wd4311 /wd4302)

# Set Unicode character set and enforce MSVC C++ standards
target_compile_definitions(BaseClasses PUBLIC UNICODE _UNICODE)
"@

Set-Content -Path "third_party/baseclasses/CMakeLists.txt" -Value $baseclass_cmake
Write-Host "Dependencies downloaded and prepared."
