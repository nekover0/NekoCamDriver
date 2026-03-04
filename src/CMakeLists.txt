add_library(NekoCamDriver SHARED
    dllmain.cpp
)

# Output as .ax file
set_target_properties(NekoCamDriver PROPERTIES SUFFIX ".ax")

target_include_directories(NekoCamDriver PUBLIC ../include)
target_link_libraries(NekoCamDriver 
    PRIVATE 
    BaseClasses
    yuv
    strmiids.lib 
    winmm.lib 
    uuid.lib
)
