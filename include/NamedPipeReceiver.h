#pragma once
#include <windows.h>

#include <atomic>
#include <string>
#include <thread>

#include "FrameBuffer.h"


class NamedPipeReceiver {
public:
    NamedPipeReceiver(const std::wstring& pipeName, FrameBuffer* frameBuffer);
    ~NamedPipeReceiver();

    bool Start();
    void Stop();
    bool IsRunning() const { return m_running; }

private:
    void ReceiveLoop();

    std::wstring m_pipeName;
    FrameBuffer* m_frameBuffer;
    HANDLE m_pipeHandle;
    std::atomic<bool> m_running;
    std::thread m_receiveThread;
};
