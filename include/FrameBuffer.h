#pragma once
#include <cstdint>
#include <mutex>
#include <vector>


class FrameBuffer {
public:
    FrameBuffer(size_t width, size_t height, size_t bpp);
    ~FrameBuffer() = default;

    void WriteFrame(const uint8_t* data, size_t size);
    bool ReadFrame(uint8_t* out_data, size_t max_size);
    void Clear();

    size_t GetWidth() const { return m_width; }
    size_t GetHeight() const { return m_height; }
    size_t GetBufferSize() const { return m_buffer.size(); }

private:
    size_t m_width;
    size_t m_height;
    size_t m_bpp;
    std::vector<uint8_t> m_buffer;
    std::mutex m_mutex;
    bool m_has_new_frame;
};
