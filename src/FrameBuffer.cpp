#include "FrameBuffer.h"

#include "SharedMemoryProtocol.h"

#include <cstring>


FrameBuffer::FrameBuffer(size_t width, size_t height, size_t bufferSize)
        : m_width(width), m_height(height), m_bufferSize(bufferSize),
            m_frameDuration100ns(NekoCam::SharedMemory::kDefaultFrameDuration100ns), m_has_valid_frame(false),
            m_timestamp100ns(0), m_sequence(0) {
    m_buffer.resize(bufferSize);
}

void FrameBuffer::Resize(size_t width, size_t height, size_t bufferSize) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_width.store(width, std::memory_order_relaxed);
    m_height.store(height, std::memory_order_relaxed);
    m_bufferSize.store(bufferSize, std::memory_order_relaxed);
    m_frameDuration100ns.store(0, std::memory_order_relaxed);
    m_buffer.resize(bufferSize);
    m_has_valid_frame = false;
    m_timestamp100ns = 0;
    m_sequence = 0;
}

void FrameBuffer::WriteFrame(const uint8_t* data, size_t size, size_t width, size_t height, uint64_t timestamp100ns,
                             uint64_t sequence, uint64_t frameDuration100ns) {
    std::lock_guard<std::mutex> lock(m_mutex);

    if (size == 0) return;

    const bool layoutChanged = m_width.load(std::memory_order_relaxed) != width ||
                               m_height.load(std::memory_order_relaxed) != height ||
                               m_frameDuration100ns.load(std::memory_order_relaxed) != frameDuration100ns;
    if (layoutChanged) {
        m_width.store(width, std::memory_order_relaxed);
        m_height.store(height, std::memory_order_relaxed);
        m_bufferSize.store(size, std::memory_order_relaxed);
        m_frameDuration100ns.store(frameDuration100ns, std::memory_order_relaxed);
        m_buffer.resize(size);
        m_has_valid_frame = false;
        m_timestamp100ns = 0;
        m_sequence = 0;
    }

    if (size != m_buffer.size()) return;

    std::memcpy(m_buffer.data(), data, size);
    m_has_valid_frame = true;
    m_timestamp100ns = timestamp100ns;
    m_sequence = sequence;
}

void FrameBuffer::WriteFrame(const uint8_t* data, size_t size, size_t width, size_t height) {
    WriteFrame(data, size, width, height, 0, 0, 0);
}

void FrameBuffer::WriteFrame(const uint8_t* data, size_t size) {
    WriteFrame(data, size, m_width.load(std::memory_order_relaxed), m_height.load(std::memory_order_relaxed));
}

bool FrameBuffer::ReadFrame(uint8_t* out_data, size_t max_size, size_t expectedWidth, size_t expectedHeight,
                            uint64_t* timestamp100ns, uint64_t* sequence) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_has_valid_frame) return false;
    if (m_width.load(std::memory_order_relaxed) != expectedWidth ||
        m_height.load(std::memory_order_relaxed) != expectedHeight) {
        return false;
    }
    if (max_size < m_buffer.size()) return false;

    std::memcpy(out_data, m_buffer.data(), m_buffer.size());
    if (timestamp100ns != nullptr) {
        *timestamp100ns = m_timestamp100ns;
    }
    if (sequence != nullptr) {
        *sequence = m_sequence;
    }
    return true;
}

bool FrameBuffer::ReadFrame(uint8_t* out_data, size_t max_size, size_t expectedWidth, size_t expectedHeight) {
    return ReadFrame(out_data, max_size, expectedWidth, expectedHeight, nullptr, nullptr);
}

bool FrameBuffer::ReadFrame(uint8_t* out_data, size_t max_size) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_has_valid_frame) return false;
    if (max_size < m_buffer.size()) return false;

    std::memcpy(out_data, m_buffer.data(), m_buffer.size());
    return true;
}

void FrameBuffer::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_has_valid_frame = false;
    m_timestamp100ns = 0;
    m_sequence = 0;
}
