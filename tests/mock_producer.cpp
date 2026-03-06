#include <windows.h>

#include <iostream>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include <libyuv.h>

#include "SharedMemoryProtocol.h"

const int WIDTH = static_cast<int>(NekoCam::SharedMemory::kFrameWidth);
const int HEIGHT = static_cast<int>(NekoCam::SharedMemory::kFrameHeight);
const int BPP = 4;
const size_t ARGB_FRAME_SIZE = WIDTH * HEIGHT * BPP;
const size_t NV12_FRAME_SIZE = NekoCam::SharedMemory::kFrameSize;

uint64_t GetSystemTime100ns() {
    FILETIME fileTime;
    GetSystemTimeAsFileTime(&fileTime);

    ULARGE_INTEGER value;
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    return value.QuadPart;
}

void GenerateTestFrame(std::vector<uint8_t>& buffer, int frameIndex) {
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
    int xPos = (frameIndex * speed) % (WIDTH - squareSize);
    int yPos = (frameIndex * speed / 2) % (HEIGHT - squareSize);

    for (int y = yPos; y < yPos + squareSize; y++) {
        for (int x = xPos; x < xPos + squareSize; x++) {
            int index = (y * WIDTH + x) * BPP;
            buffer[index] = 0;       // B
            buffer[index + 1] = 0;   // G
            buffer[index + 2] = 255; // R
            buffer[index + 3] = 255; // A
        }
    }
}

int main() {
    std::cout << "Starting Mock Producer..." << std::endl;

    const size_t mappingSize = NekoCam::SharedMemory::GetMappingSize();
    HANDLE mappingHandle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                              static_cast<DWORD>(mappingSize >> 32),
                                              static_cast<DWORD>(mappingSize & 0xffffffff),
                                              NekoCam::SharedMemory::kMappingName);
    if (mappingHandle == nullptr) {
        std::cerr << "Failed to create shared memory. Error: " << GetLastError() << std::endl;
        return 1;
    }

    auto* header = static_cast<NekoCam::SharedMemory::SharedFrameBufferHeader*>(
        MapViewOfFile(mappingHandle, FILE_MAP_ALL_ACCESS, 0, 0, mappingSize));
    if (header == nullptr) {
        std::cerr << "Failed to map shared memory. Error: " << GetLastError() << std::endl;
        CloseHandle(mappingHandle);
        return 1;
    }

    HANDLE frameReadyEvent = CreateEventW(nullptr, FALSE, FALSE, NekoCam::SharedMemory::kFrameReadyEventName);
    if (frameReadyEvent == nullptr) {
        std::cerr << "Failed to create frame-ready event. Error: " << GetLastError() << std::endl;
        UnmapViewOfFile(header);
        CloseHandle(mappingHandle);
        return 1;
    }

    if (!NekoCam::SharedMemory::HasExpectedLayout(*header)) {
        std::memset(header, 0, mappingSize);
        NekoCam::SharedMemory::InitializeLayout(*header);
    }

    std::cout << "Shared memory ready: " << "Local\\NekoCam.FrameBuffer" << std::endl;

    std::vector<uint8_t> argbBuffer(ARGB_FRAME_SIZE);
    std::vector<uint8_t> nv12Buffer(NV12_FRAME_SIZE);
    int frameIndex = 0;
    uint32_t nextSlot = 0;

    std::cout << "Transmitting 1280x720 NV12 frames at ~30 FPS..." << std::endl;

    while (true) {
        GenerateTestFrame(argbBuffer, frameIndex++);

        // Convert the test pattern to NV12 to simulate a real hardware decoder
        libyuv::ARGBToNV12(argbBuffer.data(), WIDTH * 4,
                           nv12Buffer.data(), WIDTH,
                           nv12Buffer.data() + (WIDTH * HEIGHT), WIDTH,
                           WIDTH, HEIGHT);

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

        if (frameIndex % 30 == 0) {
            std::cout << "Sent " << frameIndex << " frames..." << std::endl;
        }

        // Delay ~33ms for ~30 FPS
        Sleep(33);
    }

    CloseHandle(frameReadyEvent);
    UnmapViewOfFile(header);
    CloseHandle(mappingHandle);
    return 0;
}
