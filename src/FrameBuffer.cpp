#include "FrameBuffer.h"

#include <cstring>


FrameBuffer::FrameBuffer(size_t width, size_t height, size_t bpp)
    : m_width(width), m_height(height), m_bpp(bpp), m_has_new_frame(false) {
    m_buffer.resize(width * height * bpp);
}

void FrameBuffer::WriteFrame(const uint8_t* data, size_t size) {
    if (size != m_buffer.size()) return;

    std::lock_guard<std::mutex> lock(m_mutex);
    std::memcpy(m_buffer.data(), data, size);
    m_has_new_frame = true;
}

bool FrameBuffer::ReadFrame(uint8_t* out_data, size_t max_size) {
    if (max_size < m_buffer.size()) return false;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_has_new_frame) return false;

    std::memcpy(out_data, m_buffer.data(), m_buffer.size());
    // Retain the flag so FillBuffer can copy the same frame if the producer is slow
    return true;
}

void FrameBuffer::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_has_new_frame = false;
}
