#include <gtest/gtest.h>

#include "FrameBuffer.h"


TEST(FrameBufferTest, Initialization) {
    FrameBuffer fb(1280, 720, 2);  // NV12
    EXPECT_EQ(fb.GetWidth(), 1280);
    EXPECT_EQ(fb.GetHeight(), 720);
    EXPECT_EQ(fb.GetBufferSize(), 1280 * 720 * 2);
}

TEST(FrameBufferTest, WriteReadData) {
    FrameBuffer fb(2, 2, 1);
    EXPECT_EQ(fb.GetBufferSize(), 4);

    std::vector<uint8_t> inData = {10, 20, 30, 40};
    fb.WriteFrame(inData.data(), inData.size());

    std::vector<uint8_t> outData(4, 0);
    bool readSuccess = fb.ReadFrame(outData.data(), outData.size());

    EXPECT_TRUE(readSuccess);
    EXPECT_EQ(inData, outData);
}
