add_executable(NekoCamTests
    test_main.cpp
    ../src/FrameBuffer.cpp
    ../src/NamedPipeReceiver.cpp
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

add_executable(NekoCamMockProducer mock_producer.cpp)
