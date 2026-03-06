#pragma once

#include <windows.h>

#include <atomic>
#include <thread>

#include "FrameBuffer.h"
#include "SharedMemoryProtocol.h"


class SharedMemoryReceiver {
public:
    explicit SharedMemoryReceiver(FrameBuffer* frameBuffer);
    ~SharedMemoryReceiver();

    bool Start();
    void Stop();
    bool IsRunning() const { return m_running; }

private:
    bool OpenOrCreateSharedMemory();
    void CloseSharedMemory();
    void ReceiveLoop();

    FrameBuffer* m_frameBuffer;
    HANDLE m_mappingHandle;
    HANDLE m_frameReadyEvent;
    NekoCam::SharedMemory::SharedFrameBufferHeader* m_header;
    std::atomic<bool> m_running;
    std::thread m_receiveThread;
};