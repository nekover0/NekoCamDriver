add_executable(NekoCamTests
    test_main.cpp
)

target_include_directories(NekoCamTests PUBLIC ../include)
target_link_libraries(NekoCamTests 
    PRIVATE 
    gtest_main
    gtest
    yuv
)

include(GoogleTest)
gtest_discover_tests(NekoCamTests)
