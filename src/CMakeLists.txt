add_library(NekoCamDriver SHARED
    dllmain.cpp
    NekoCamFilter.cpp
    NekoCamPin.cpp
    FrameBuffer.cpp
    SharedMemoryReceiver.cpp
    FormatConverter.cpp
    NekoCamDriver.def
)

# Output as .ax file
set_target_properties(NekoCamDriver PROPERTIES SUFFIX ".ax")

target_include_directories(NekoCamDriver PUBLIC ../include ${libyuv_SOURCE_DIR}/include)
target_compile_options(NekoCamDriver PRIVATE /Zc:strictStrings-)
target_link_libraries(NekoCamDriver 
    PRIVATE 
    BaseClasses
    yuv
    strmiids.lib 
    winmm.lib 
    uuid.lib
    ole32.lib
    oleaut32.lib
)
