#include <gtest/gtest.h>

#include <array>
#include <vector>

#include "FrameBuffer.h"
#include "FormatConverter.h"
#include "SharedMemoryProtocol.h"

#ifdef _WIN32
#include <crtdbg.h>
struct CrtCheckSetup {
    CrtCheckSetup() {
        _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
    }
} g_crtCheckSetup;
#endif

TEST(FrameBufferTest, Initialization) {
    FrameBuffer fb(1280, 720, 1280 * 720 * 3 / 2);  // NV12
    EXPECT_EQ(fb.GetWidth(), 1280);
    EXPECT_EQ(fb.GetHeight(), 720);
    EXPECT_EQ(fb.GetBufferSize(), 1280 * 720 * 3 / 2);
}

TEST(FrameBufferTest, WriteReadRetainsLastValidFrameUntilClear) {
    FrameBuffer fb(2, 2, 4);
    EXPECT_EQ(fb.GetBufferSize(), 4);

    std::vector<uint8_t> inData = {10, 20, 30, 40};
    fb.WriteFrame(inData.data(), inData.size());

    std::vector<uint8_t> outData(4, 0);
    bool readSuccess = fb.ReadFrame(outData.data(), outData.size());

    EXPECT_TRUE(readSuccess);
    EXPECT_EQ(inData, outData);
    
    // Read again should succeed because we don't clear automatically
    bool readSuccess2 = fb.ReadFrame(outData.data(), outData.size());
    EXPECT_TRUE(readSuccess2);
    
    // Clear buffer explicitly
    fb.Clear();
    bool readSuccess3 = fb.ReadFrame(outData.data(), outData.size());
    EXPECT_FALSE(readSuccess3);
}

TEST(FrameBufferTest, InvalidWriteDoesNotDiscardPreviousValidFrame) {
    FrameBuffer fb(2, 2, 4);

    const std::array<uint8_t, 4> validData = {1, 2, 3, 4};
    const std::array<uint8_t, 3> invalidData = {9, 9, 9};
    std::array<uint8_t, 4> outData = {0, 0, 0, 0};

    fb.WriteFrame(validData.data(), validData.size());
    fb.WriteFrame(invalidData.data(), invalidData.size());

    EXPECT_TRUE(fb.ReadFrame(outData.data(), outData.size()));
    EXPECT_EQ(validData, outData);
}

TEST(FrameBufferTest, LayoutMismatchReturnsFalse) {
    FrameBuffer fb(1280, 720, NekoCam::SharedMemory::GetNv12FrameSize(1280, 720));

    std::vector<uint8_t> frame(NekoCam::SharedMemory::GetNv12FrameSize(1280, 720), 0x2A);
    std::vector<uint8_t> out(frame.size(), 0);

    fb.WriteFrame(frame.data(), frame.size(), 1280, 720);

    EXPECT_FALSE(fb.ReadFrame(out.data(), out.size(), 1920, 1080));
    EXPECT_TRUE(fb.ReadFrame(out.data(), out.size(), 1280, 720));
}

TEST(FrameBufferTest, DynamicWriteUpdatesLayout) {
    FrameBuffer fb(1280, 720, NekoCam::SharedMemory::GetNv12FrameSize(1280, 720));

    const size_t frameSize1080 = NekoCam::SharedMemory::GetNv12FrameSize(1920, 1080);
    std::vector<uint8_t> frame(frameSize1080, 0x55);
    std::vector<uint8_t> out(frameSize1080, 0);

    fb.WriteFrame(frame.data(), frame.size(), 1920, 1080, 100, 2,
                  NekoCam::SharedMemory::kFrameDuration30Fps100ns);

    EXPECT_EQ(fb.GetWidth(), 1920U);
    EXPECT_EQ(fb.GetHeight(), 1080U);
    EXPECT_EQ(fb.GetBufferSize(), frameSize1080);
    EXPECT_EQ(fb.GetFrameDuration100ns(), NekoCam::SharedMemory::kFrameDuration30Fps100ns);
    EXPECT_TRUE(fb.ReadFrame(out.data(), out.size(), 1920, 1080));
    EXPECT_EQ(frame, out);
}

TEST(FrameBufferTest, ReadFrameReturnsTimestampAndSequence) {
    FrameBuffer fb(2, 2, 4);

    const std::array<uint8_t, 4> frame = {7, 8, 9, 10};
    std::array<uint8_t, 4> out = {0, 0, 0, 0};
    uint64_t timestamp100ns = 0;
    uint64_t sequence = 0;

    fb.WriteFrame(frame.data(), frame.size(), 2, 2, 123456ULL, 42ULL,
                  NekoCam::SharedMemory::kFrameDuration30Fps100ns);

    EXPECT_TRUE(fb.ReadFrame(out.data(), out.size(), 2, 2, &timestamp100ns, &sequence));
    EXPECT_EQ(frame, out);
    EXPECT_EQ(timestamp100ns, 123456ULL);
    EXPECT_EQ(sequence, 42ULL);
}

TEST(SharedMemoryProtocolTest, InitializeLayoutSupports1080p) {
    NekoCam::SharedMemory::SharedFrameBufferHeader header = {};
    NekoCam::SharedMemory::InitializeLayout(header, 1920, 1080,
                                            NekoCam::SharedMemory::kFrameDuration30Fps100ns);

    EXPECT_TRUE(NekoCam::SharedMemory::HasExpectedLayout(header));
    EXPECT_EQ(header.width, 1920U);
    EXPECT_EQ(header.height, 1080U);
    EXPECT_EQ(header.frameDuration100ns, NekoCam::SharedMemory::kFrameDuration30Fps100ns);
    EXPECT_EQ(header.slotSize, NekoCam::SharedMemory::GetNv12FrameSize(1920, 1080));
}

TEST(SharedMemoryProtocolTest, RejectsUnsupportedDimensions) {
    NekoCam::SharedMemory::SharedFrameBufferHeader header = {};
    NekoCam::SharedMemory::InitializeLayout(header, 1280, 720,
                                            NekoCam::SharedMemory::kFrameDuration30Fps100ns);
    header.width = 1024;
    header.slotSize = static_cast<uint32_t>(NekoCam::SharedMemory::GetNv12FrameSize(1024, 768));

    EXPECT_FALSE(NekoCam::SharedMemory::HasExpectedLayout(header));
}

TEST(SharedMemoryProtocolTest, RejectsUnsupportedFrameDurationForResolution) {
    NekoCam::SharedMemory::SharedFrameBufferHeader header = {};
    NekoCam::SharedMemory::InitializeLayout(header, 1920, 1080,
                                            NekoCam::SharedMemory::kFrameDuration60Fps100ns);

    EXPECT_FALSE(NekoCam::SharedMemory::HasExpectedLayout(header));
}

TEST(FormatConverterTest, ARGBToI420_ColorAccuracy) {
    const int width = 2;
    const int height = 2;
    // libyuv ARGB is B, G, R, A in memory
    // Let's test Pure Red: R=255, G=0, B=0
    std::vector<uint8_t> argb = {
        0, 0, 255, 255,   0, 0, 255, 255,
        0, 0, 255, 255,   0, 0, 255, 255
    };
    
    std::vector<uint8_t> y(width * height);
    std::vector<uint8_t> u(width * height / 4);
    std::vector<uint8_t> v(width * height / 4);
    
    FormatConverter::ARGBToI420(
        argb.data(), width * 4,
        y.data(), width,
        u.data(), width / 2,
        v.data(), width / 2,
        width, height
    );
    
    for (int i = 0; i < 4; i++) {
        EXPECT_GE(y[i], 70);
        EXPECT_LE(y[i], 90);   // usually ~82
    }
    
    EXPECT_GE(u[0], 80);
    EXPECT_LE(u[0], 100);  // usually ~90
    
    EXPECT_GE(v[0], 230);
    EXPECT_LE(v[0], 255);  // usually ~240
}

TEST(FormatConverterTest, ARGBToNV12_ColorAccuracy) {
    const int width = 2;
    const int height = 2;
    // Test Pure Green: R=0, G=255, B=0
    std::vector<uint8_t> argb = {
        0, 255, 0, 255,   0, 255, 0, 255,
        0, 255, 0, 255,   0, 255, 0, 255
    };
    
    std::vector<uint8_t> y(width * height);
    std::vector<uint8_t> uv(width * height / 2);
    
    FormatConverter::ARGBToNV12(
        argb.data(), width * 4,
        y.data(), width,
        uv.data(), width,
        width, height
    );
    
    for (int i = 0; i < 4; i++) {
        EXPECT_GE(y[i], 140);
        EXPECT_LE(y[i], 160);  // usually ~150
    }
    
    EXPECT_EQ(uv.size(), 2);
    EXPECT_GE(uv[0], 35);
    EXPECT_LE(uv[0], 55);   // U usually ~43
    EXPECT_GE(uv[1], 15);
    EXPECT_LE(uv[1], 35);   // V usually ~21
}

TEST(FormatConverterTest, ARGBToYUY2_ColorAccuracy) {
    const int width = 2;
    const int height = 2;
    // Test Pure Blue: R=0, G=0, B=255
    std::vector<uint8_t> argb = {
        255, 0, 0, 255,   255, 0, 0, 255,
        255, 0, 0, 255,   255, 0, 0, 255
    };
    
    std::vector<uint8_t> yuy2(width * height * 2);
    
    FormatConverter::ARGBToYUY2(
        argb.data(), width * 4,
        yuy2.data(), width * 2,
        width, height
    );
    
    EXPECT_GE(yuy2[0], 20); // Y0 usually ~29-41
    EXPECT_LE(yuy2[0], 45);
    
    EXPECT_GE(yuy2[1], 235); // U0 usually ~239-255
    EXPECT_LE(yuy2[1], 255);
    
    EXPECT_GE(yuy2[2], 20); // Y1
    EXPECT_LE(yuy2[2], 45);
    
    EXPECT_GE(yuy2[3], 95); // V0 usually ~107
    EXPECT_LE(yuy2[3], 120);
}

