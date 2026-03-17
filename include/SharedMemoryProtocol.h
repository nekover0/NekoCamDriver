#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace NekoCam::SharedMemory {

inline constexpr wchar_t kMappingName[] = L"Local\\NekoCam.FrameBuffer";
inline constexpr wchar_t kFrameReadyEventName[] = L"Local\\NekoCam.FrameReady";
inline constexpr uint32_t kMagic = 0x4F4B454Eu;
inline constexpr uint32_t kVersion = 3;
inline constexpr uint32_t kFrameWidth = 1280;
inline constexpr uint32_t kFrameHeight = 720;
inline constexpr uint64_t kFrameDuration30Fps100ns = 333333;
inline constexpr uint64_t kFrameDuration60Fps100ns = 166667;
inline constexpr uint64_t kDefaultFrameDuration100ns = kFrameDuration30Fps100ns;
inline constexpr uint32_t kMaxFrameWidth = 1920;
inline constexpr uint32_t kMaxFrameHeight = 1080;
inline constexpr uint32_t kSlotCount = 3;
inline constexpr uint32_t kPixelFormatNv12 = 1;
inline constexpr size_t GetNv12FrameSize(uint32_t width, uint32_t height) {
    return static_cast<size_t>(width) * height * 3 / 2;
}

inline constexpr size_t kFrameSize = GetNv12FrameSize(kFrameWidth, kFrameHeight);
inline constexpr size_t kMaxFrameSize = GetNv12FrameSize(kMaxFrameWidth, kMaxFrameHeight);

inline constexpr bool IsSupportedFrameDimensions(uint32_t width, uint32_t height) {
    return (width == 1280 && height == 720) || (width == 1920 && height == 1080);
}

inline constexpr bool IsSupportedMode(uint32_t width, uint32_t height, uint64_t frameDuration100ns) {
    return (width == 1280 && height == 720 && frameDuration100ns == kFrameDuration30Fps100ns) ||
           (width == 1920 && height == 1080 && frameDuration100ns == kFrameDuration30Fps100ns) ||
           (width == 1280 && height == 720 && frameDuration100ns == kFrameDuration60Fps100ns);
}

struct alignas(64) SharedFrameBufferHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t width;
    uint32_t height;
    uint32_t slotCount;
    uint32_t slotSize;
    uint32_t pixelFormat;
    uint32_t reserved0;
    uint32_t publishedSlot;
    uint32_t reserved1;
    uint64_t sequence;
    uint64_t timestamp100ns;
    uint64_t frameDuration100ns;
    uint64_t producerHeartbeat100ns;
    uint64_t reserved[4];
};

static_assert(std::atomic_ref<uint32_t>::required_alignment <= alignof(SharedFrameBufferHeader));
static_assert(std::atomic_ref<uint64_t>::required_alignment <= alignof(SharedFrameBufferHeader));

inline constexpr size_t GetMappingSize(uint32_t slotSize = static_cast<uint32_t>(kMaxFrameSize),
                                       uint32_t slotCount = kSlotCount) {
    return sizeof(SharedFrameBufferHeader) + (static_cast<size_t>(slotSize) * slotCount);
}

inline bool HasExpectedLayout(const SharedFrameBufferHeader& header) {
    return header.magic == kMagic && header.version == kVersion &&
           IsSupportedMode(header.width, header.height, header.frameDuration100ns) && header.slotCount == kSlotCount &&
           header.slotSize == GetNv12FrameSize(header.width, header.height) && header.pixelFormat == kPixelFormatNv12;
}

inline void InitializeLayout(SharedFrameBufferHeader& header, uint32_t width = kFrameWidth, uint32_t height = kFrameHeight,
                             uint64_t frameDuration100ns = kDefaultFrameDuration100ns) {
    header.magic = kMagic;
    header.version = kVersion;
    header.width = width;
    header.height = height;
    header.slotCount = kSlotCount;
    header.slotSize = static_cast<uint32_t>(GetNv12FrameSize(width, height));
    header.pixelFormat = kPixelFormatNv12;
    header.reserved0 = 0;
    header.publishedSlot = 0;
    header.reserved1 = 0;
    header.sequence = 0;
    header.timestamp100ns = 0;
    header.frameDuration100ns = frameDuration100ns;
    header.producerHeartbeat100ns = 0;
    for (auto& value : header.reserved) {
        value = 0;
    }
}

inline std::atomic_ref<uint32_t> PublishedSlotRef(SharedFrameBufferHeader& header) {
    return std::atomic_ref<uint32_t>(header.publishedSlot);
}

inline std::atomic_ref<const uint32_t> PublishedSlotRef(const SharedFrameBufferHeader& header) {
    return std::atomic_ref<const uint32_t>(header.publishedSlot);
}

inline std::atomic_ref<uint64_t> SequenceRef(SharedFrameBufferHeader& header) {
    return std::atomic_ref<uint64_t>(header.sequence);
}

inline std::atomic_ref<const uint64_t> SequenceRef(const SharedFrameBufferHeader& header) {
    return std::atomic_ref<const uint64_t>(header.sequence);
}

inline std::atomic_ref<uint64_t> TimestampRef(SharedFrameBufferHeader& header) {
    return std::atomic_ref<uint64_t>(header.timestamp100ns);
}

inline std::atomic_ref<uint64_t> ProducerHeartbeatRef(SharedFrameBufferHeader& header) {
    return std::atomic_ref<uint64_t>(header.producerHeartbeat100ns);
}

inline bool IsWriteInProgress(uint64_t sequence) {
    return (sequence & 1ULL) != 0;
}

inline uint8_t* GetSlotData(SharedFrameBufferHeader& header, size_t slotIndex) {
    auto* base = reinterpret_cast<uint8_t*>(&header) + sizeof(SharedFrameBufferHeader);
    return base + (slotIndex * header.slotSize);
}

inline const uint8_t* GetSlotData(const SharedFrameBufferHeader& header, size_t slotIndex) {
    auto* base = reinterpret_cast<const uint8_t*>(&header) + sizeof(SharedFrameBufferHeader);
    return base + (slotIndex * header.slotSize);
}

}  // namespace NekoCam::SharedMemory