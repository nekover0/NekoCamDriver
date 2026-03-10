#include <windows.h>

#include <mmsystem.h>

#include <chrono>
#include <cstring>
#include <iostream>
#include <string_view>
#include <thread>
#include <vector>

#include <libyuv.h>

#include "SharedMemoryProtocol.h"

namespace {

struct ProducerMode {
    int width;
    int height;
    int fps;
    std::string_view name;
};

class FramePacer {
public:
    explicit FramePacer(int fps)
        : m_frameInterval(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
              std::chrono::duration<double>(1.0 / static_cast<double>(fps)))) {
        m_nextDeadline = std::chrono::steady_clock::now() + m_frameInterval;
    }

    void WaitForNextFrame() {
        using namespace std::chrono_literals;

        while (true) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= m_nextDeadline) {
                break;
            }

            const auto remaining = m_nextDeadline - now;
            if (remaining > 2ms) {
                std::this_thread::sleep_for(remaining - 1ms);
            } else {
                SwitchToThread();
            }
        }

        const auto now = std::chrono::steady_clock::now();
        if (now - m_nextDeadline > (m_frameInterval * 2)) {
            m_nextDeadline = now + m_frameInterval;
        } else {
            m_nextDeadline += m_frameInterval;
        }
    }

private:
    std::chrono::steady_clock::duration m_frameInterval;
    std::chrono::steady_clock::time_point m_nextDeadline;
};

constexpr int kBytesPerArgbPixel = 4;

constexpr ProducerMode kProducerModes[] = {
    {1280, 720, 30, "720p30"},
    {1920, 1080, 30, "1080p30"},
    {1280, 720, 60, "720p60"},
};

const ProducerMode* ParseMode(int argc, char** argv) {
    if (argc < 2) {
        return &kProducerModes[0];
    }

    const std::string_view requestedMode(argv[1]);
    for (const auto& mode : kProducerModes) {
        if (mode.name == requestedMode) {
            return &mode;
        }
    }

    return nullptr;
}

size_t GetArgbFrameSize(const ProducerMode& mode) {
    return static_cast<size_t>(mode.width) * mode.height * kBytesPerArgbPixel;
}

size_t GetNv12FrameSize(const ProducerMode& mode) {
    return NekoCam::SharedMemory::GetNv12FrameSize(mode.width, mode.height);
}

uint64_t GetFrameDuration100ns(const ProducerMode& mode) {
    return static_cast<uint64_t>(10000000 / mode.fps);
}

}  // namespace

uint64_t GetSystemTime100ns() {
    FILETIME fileTime;
    GetSystemTimeAsFileTime(&fileTime);

    ULARGE_INTEGER value;
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    return value.QuadPart;
}

void GenerateTestFrame(std::vector<uint8_t>& buffer, int frameIndex, const ProducerMode& mode) {
    // Fill background with a slowly color-cycling blue
    uint8_t bgBlue = 100 + (frameIndex % 155);
    for (size_t i = 0; i < buffer.size(); i += 4) {
        buffer[i] = bgBlue;  // B
        buffer[i+1] = 50;    // G
        buffer[i+2] = 50;    // R
        buffer[i+3] = 255;   // A
    }

    // Draw a moving red rectangle
    int squareSize = 200;
    int speed = 8;
    int xPos = (frameIndex * speed) % (mode.width - squareSize);
    int yPos = (frameIndex * speed / 2) % (mode.height - squareSize);

    for (int y = yPos; y < yPos + squareSize; y++) {
        for (int x = xPos; x < xPos + squareSize; x++) {
            int index = (y * mode.width + x) * kBytesPerArgbPixel;
            buffer[index] = 0;       // B
            buffer[index + 1] = 0;   // G
            buffer[index + 2] = 255; // R
            buffer[index + 3] = 255; // A
        }
    }
}

int main(int argc, char** argv) {
    std::cout << "Starting Mock Producer..." << std::endl;

    const MMRESULT timerResult = timeBeginPeriod(1);

    const auto* selectedMode = ParseMode(argc, argv);
    if (selectedMode == nullptr) {
        std::cerr << "Unsupported mode. Use one of: 720p30, 1080p30, 720p60" << std::endl;
        if (timerResult == TIMERR_NOERROR) {
            timeEndPeriod(1);
        }
        return 1;
    }

    const size_t mappingSize = NekoCam::SharedMemory::GetMappingSize();
    HANDLE mappingHandle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                              static_cast<DWORD>(mappingSize >> 32),
                                              static_cast<DWORD>(mappingSize & 0xffffffff),
                                              NekoCam::SharedMemory::kMappingName);
    if (mappingHandle == nullptr) {
        std::cerr << "Failed to create shared memory. Error: " << GetLastError() << std::endl;
        if (timerResult == TIMERR_NOERROR) {
            timeEndPeriod(1);
        }
        return 1;
    }

    auto* header = static_cast<NekoCam::SharedMemory::SharedFrameBufferHeader*>(
        MapViewOfFile(mappingHandle, FILE_MAP_ALL_ACCESS, 0, 0, mappingSize));
    if (header == nullptr) {
        std::cerr << "Failed to map shared memory. Error: " << GetLastError() << std::endl;
        CloseHandle(mappingHandle);
        if (timerResult == TIMERR_NOERROR) {
            timeEndPeriod(1);
        }
        return 1;
    }

    HANDLE frameReadyEvent = CreateEventW(nullptr, FALSE, FALSE, NekoCam::SharedMemory::kFrameReadyEventName);
    if (frameReadyEvent == nullptr) {
        std::cerr << "Failed to create frame-ready event. Error: " << GetLastError() << std::endl;
        UnmapViewOfFile(header);
        CloseHandle(mappingHandle);
        if (timerResult == TIMERR_NOERROR) {
            timeEndPeriod(1);
        }
        return 1;
    }

    if (!NekoCam::SharedMemory::HasExpectedLayout(*header) ||
        header->width != static_cast<uint32_t>(selectedMode->width) ||
        header->height != static_cast<uint32_t>(selectedMode->height) ||
        header->frameDuration100ns != GetFrameDuration100ns(*selectedMode)) {
        std::memset(header, 0, mappingSize);
        NekoCam::SharedMemory::InitializeLayout(*header, selectedMode->width, selectedMode->height,
                                                GetFrameDuration100ns(*selectedMode));
    }

    std::cout << "Shared memory ready: " << "Local\\NekoCam.FrameBuffer" << std::endl;

    std::vector<uint8_t> argbBuffer(GetArgbFrameSize(*selectedMode));
    std::vector<uint8_t> nv12Buffer(GetNv12FrameSize(*selectedMode));
    FramePacer pacer(selectedMode->fps);
    int frameIndex = 0;
    uint32_t nextSlot = 0;

    std::cout << "Transmitting " << selectedMode->width << "x" << selectedMode->height
              << " NV12 frames at ~" << selectedMode->fps << " FPS..." << std::endl;

    while (true) {
        GenerateTestFrame(argbBuffer, frameIndex++, *selectedMode);

        // Convert the test pattern to NV12 to simulate a real hardware decoder
        libyuv::ARGBToNV12(argbBuffer.data(), selectedMode->width * kBytesPerArgbPixel,
                           nv12Buffer.data(), selectedMode->width,
                           nv12Buffer.data() + (selectedMode->width * selectedMode->height), selectedMode->width,
                           selectedMode->width, selectedMode->height);

        auto sequence = NekoCam::SharedMemory::SequenceRef(*header).load(std::memory_order_acquire);
        if (NekoCam::SharedMemory::IsWriteInProgress(sequence)) {
            ++sequence;
        }

        NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 1, std::memory_order_release);
        std::memcpy(NekoCam::SharedMemory::GetSlotData(*header, nextSlot), nv12Buffer.data(), nv12Buffer.size());
        NekoCam::SharedMemory::TimestampRef(*header).store(GetSystemTime100ns(), std::memory_order_release);
        NekoCam::SharedMemory::ProducerHeartbeatRef(*header).store(GetSystemTime100ns(), std::memory_order_release);
        NekoCam::SharedMemory::PublishedSlotRef(*header).store(nextSlot, std::memory_order_release);
        NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 2, std::memory_order_release);
        SetEvent(frameReadyEvent);

        nextSlot = (nextSlot + 1) % header->slotCount;

        if (frameIndex % selectedMode->fps == 0) {
            std::cout << "Sent " << frameIndex << " frames..." << std::endl;
        }

        pacer.WaitForNextFrame();
    }

    CloseHandle(frameReadyEvent);
    UnmapViewOfFile(header);
    CloseHandle(mappingHandle);
    if (timerResult == TIMERR_NOERROR) {
        timeEndPeriod(1);
    }
    return 0;
}
