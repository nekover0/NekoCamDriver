add_executable(NekoCamTests
    test_main.cpp
    ../src/FrameBuffer.cpp
    ../src/NamedPipeReceiver.cpp
    ../src/FormatConverter.cpp
)

target_include_directories(NekoCamTests PUBLIC 
    ../include
    ${libyuv_SOURCE_DIR}/include
)
target_link_libraries(NekoCamTests 
    PRIVATE 
    gtest_main
    gtest
    yuv
)

include(GoogleTest)
gtest_discover_tests(NekoCamTests)

add_executable(NekoCamMockProducer mock_producer.cpp)
target_include_directories(NekoCamMockProducer PUBLIC ${libyuv_SOURCE_DIR}/include)
target_link_libraries(NekoCamMockProducer PRIVATE yuv)
