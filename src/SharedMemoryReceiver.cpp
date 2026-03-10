#include "SharedMemoryReceiver.h"

#include <cstring>
#include <vector>

namespace {

constexpr uint64_t kDisconnectTimeout100ns = 10000000ULL;

uint64_t GetSystemTime100ns() {
    FILETIME fileTime;
    GetSystemTimeAsFileTime(&fileTime);

    ULARGE_INTEGER value;
    value.LowPart = fileTime.dwLowDateTime;
    value.HighPart = fileTime.dwHighDateTime;
    return value.QuadPart;
}

uint64_t GetDisconnectThreshold100ns(uint64_t frameDuration100ns) {
    const uint64_t frameBudget100ns = frameDuration100ns * 30ULL;
    return frameBudget100ns > kDisconnectTimeout100ns ? frameBudget100ns : kDisconnectTimeout100ns;
}

}  // namespace

SharedMemoryReceiver::SharedMemoryReceiver(FrameBuffer* frameBuffer)
    : m_frameBuffer(frameBuffer), m_mappingHandle(nullptr), m_frameReadyEvent(nullptr), m_header(nullptr),
      m_running(false) {}

SharedMemoryReceiver::~SharedMemoryReceiver() {
    Stop();
}

bool SharedMemoryReceiver::Start() {
    if (m_running) {
        return true;
    }

    m_running = true;
    m_receiveThread = std::thread(&SharedMemoryReceiver::ReceiveLoop, this);
    return true;
}

void SharedMemoryReceiver::Stop() {
    m_running = false;

    if (m_frameReadyEvent != nullptr) {
        SetEvent(m_frameReadyEvent);
    }

    if (m_receiveThread.joinable()) {
        m_receiveThread.join();
    }

    CloseSharedMemory();
}

bool SharedMemoryReceiver::OpenOrCreateSharedMemory() {
    if (m_header != nullptr) {
        return true;
    }

    const size_t mappingSize = NekoCam::SharedMemory::GetMappingSize();
    HANDLE mappingHandle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                              static_cast<DWORD>(mappingSize >> 32),
                                              static_cast<DWORD>(mappingSize & 0xffffffff),
                                              NekoCam::SharedMemory::kMappingName);
    if (mappingHandle == nullptr) {
        return false;
    }

    const bool createdNew = GetLastError() != ERROR_ALREADY_EXISTS;
    auto* header = static_cast<NekoCam::SharedMemory::SharedFrameBufferHeader*>(
        MapViewOfFile(mappingHandle, FILE_MAP_ALL_ACCESS, 0, 0, mappingSize));
    if (header == nullptr) {
        CloseHandle(mappingHandle);
        return false;
    }

    HANDLE frameReadyEvent = CreateEventW(nullptr, FALSE, FALSE, NekoCam::SharedMemory::kFrameReadyEventName);
    if (frameReadyEvent == nullptr) {
        UnmapViewOfFile(header);
        CloseHandle(mappingHandle);
        return false;
    }

    if (createdNew || !NekoCam::SharedMemory::HasExpectedLayout(*header)) {
        std::memset(header, 0, mappingSize);
        NekoCam::SharedMemory::InitializeLayout(*header);
    }

    m_mappingHandle = mappingHandle;
    m_frameReadyEvent = frameReadyEvent;
    m_header = header;
    return true;
}

void SharedMemoryReceiver::CloseSharedMemory() {
    if (m_header != nullptr) {
        UnmapViewOfFile(m_header);
        m_header = nullptr;
    }

    if (m_mappingHandle != nullptr) {
        CloseHandle(m_mappingHandle);
        m_mappingHandle = nullptr;
    }

    if (m_frameReadyEvent != nullptr) {
        CloseHandle(m_frameReadyEvent);
        m_frameReadyEvent = nullptr;
    }
}

void SharedMemoryReceiver::ReceiveLoop() {
    std::vector<uint8_t> tempBuffer(m_frameBuffer->GetBufferSize());
    uint64_t lastCommittedSequence = 0;
    uint64_t lastFrameArrival100ns = 0;

    while (m_running) {
        if (!OpenOrCreateSharedMemory()) {
            Sleep(100);
            continue;
        }

        const DWORD waitResult = WaitForSingleObject(m_frameReadyEvent, 100);
        if (!m_running) {
            break;
        }

        if (waitResult != WAIT_OBJECT_0 && waitResult != WAIT_TIMEOUT) {
            CloseSharedMemory();
            Sleep(50);
            continue;
        }

        if (!NekoCam::SharedMemory::HasExpectedLayout(*m_header)) {
            CloseSharedMemory();
            Sleep(50);
            continue;
        }

        const auto now100ns = GetSystemTime100ns();
        if (lastFrameArrival100ns != 0 &&
            now100ns - lastFrameArrival100ns > GetDisconnectThreshold100ns(m_header->frameDuration100ns)) {
            m_frameBuffer->Clear();
            lastFrameArrival100ns = 0;
        }

        const auto startSequence = NekoCam::SharedMemory::SequenceRef(*m_header).load(std::memory_order_acquire);
        if (startSequence == 0 || startSequence == lastCommittedSequence ||
            NekoCam::SharedMemory::IsWriteInProgress(startSequence)) {
            continue;
        }

        const auto publishedSlot = NekoCam::SharedMemory::PublishedSlotRef(*m_header).load(std::memory_order_acquire);
        if (publishedSlot >= m_header->slotCount) {
            continue;
        }

        const size_t slotSize = m_header->slotSize;
        if (slotSize != tempBuffer.size()) {
            tempBuffer.resize(slotSize);
        }

        std::memcpy(tempBuffer.data(), NekoCam::SharedMemory::GetSlotData(*m_header, publishedSlot), tempBuffer.size());

        const auto endSequence = NekoCam::SharedMemory::SequenceRef(*m_header).load(std::memory_order_acquire);
        if (endSequence != startSequence || NekoCam::SharedMemory::IsWriteInProgress(endSequence)) {
            continue;
        }

        const auto frameTimestamp100ns = m_header->timestamp100ns;
        NekoCam::SharedMemory::ProducerHeartbeatRef(*m_header).store(GetSystemTime100ns(), std::memory_order_release);
        m_frameBuffer->WriteFrame(tempBuffer.data(), tempBuffer.size(), m_header->width, m_header->height,
                                  frameTimestamp100ns, endSequence, m_header->frameDuration100ns);
        lastFrameArrival100ns = now100ns;
        lastCommittedSequence = endSequence;
    }
}