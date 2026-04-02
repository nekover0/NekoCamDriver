#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>


class FrameBuffer {
public:
    FrameBuffer(size_t width, size_t height, size_t bufferSize);
    ~FrameBuffer() = default;

    void Resize(size_t width, size_t height, size_t bufferSize);
    void WriteFrame(const uint8_t* data, size_t size, size_t width, size_t height, uint64_t timestamp100ns,
                    uint64_t sequence, uint64_t frameDuration100ns);
    void WriteFrame(const uint8_t* data, size_t size, size_t width, size_t height);
    void WriteFrame(const uint8_t* data, size_t size);
    bool ReadFrame(uint8_t* out_data, size_t max_size, size_t expectedWidth, size_t expectedHeight,
                   uint64_t* timestamp100ns, uint64_t* sequence);
    bool ReadFrame(uint8_t* out_data, size_t max_size, size_t expectedWidth, size_t expectedHeight);
    bool ReadFrame(uint8_t* out_data, size_t max_size);
    void Clear();

    size_t GetWidth() const { return m_width; }
    size_t GetHeight() const { return m_height; }
    size_t GetBufferSize() const { return m_buffer.size(); }
    uint64_t GetFrameDuration100ns() const { return m_frameDuration100ns; }
    bool HasValidFrame() const { return m_has_valid_frame; }

private:
    std::atomic<size_t> m_width;
    std::atomic<size_t> m_height;
    std::atomic<size_t> m_bufferSize;
    std::atomic<uint64_t> m_frameDuration100ns;
    std::vector<uint8_t> m_buffer;
    std::mutex m_mutex;
    bool m_has_valid_frame;
    uint64_t m_timestamp100ns;
    uint64_t m_sequence;
};
