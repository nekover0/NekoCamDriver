#include "NamedPipeReceiver.h"

#include <vector>


NamedPipeReceiver::NamedPipeReceiver(const std::wstring& pipeName, FrameBuffer* frameBuffer)
    : m_pipeName(pipeName), m_frameBuffer(frameBuffer), m_pipeHandle(INVALID_HANDLE_VALUE), m_running(false) {}

NamedPipeReceiver::~NamedPipeReceiver() {
    Stop();
}

bool NamedPipeReceiver::Start() {
    if (m_running) return true;

    m_running = true;
    m_receiveThread = std::thread(&NamedPipeReceiver::ReceiveLoop, this);
    return true;
}

void NamedPipeReceiver::Stop() {
    m_running = false;
    if (m_pipeHandle != INVALID_HANDLE_VALUE) {
        CancelIoEx(m_pipeHandle, nullptr);
        CloseHandle(m_pipeHandle);
        m_pipeHandle = INVALID_HANDLE_VALUE;
    }

    if (m_receiveThread.joinable()) {
        m_receiveThread.join();
    }
}

void NamedPipeReceiver::ReceiveLoop() {
    std::vector<uint8_t> tempBuffer(m_frameBuffer->GetBufferSize());

    while (m_running) {
        BOOL pipeAvailable = WaitNamedPipeW(m_pipeName.c_str(), 100);
        if (!pipeAvailable) {
            continue;
        }

        m_pipeHandle = CreateFileW(m_pipeName.c_str(), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);

        if (m_pipeHandle != INVALID_HANDLE_VALUE) {
            DWORD bytesRead = 0;
            while (m_running) {
                BOOL result =
                    ReadFile(m_pipeHandle, tempBuffer.data(), static_cast<DWORD>(tempBuffer.size()), &bytesRead, NULL);
                if (!result || bytesRead == 0) {
                    m_frameBuffer->Clear();
                    break;
                }

                if (bytesRead == tempBuffer.size()) {
                    m_frameBuffer->WriteFrame(tempBuffer.data(), tempBuffer.size());
                } else if (bytesRead > 0) {
                    DWORD totalRead = bytesRead;
                    while (totalRead < tempBuffer.size() && m_running) {
                        DWORD chunkRead = 0;
                        result = ReadFile(m_pipeHandle, tempBuffer.data() + totalRead,
                                          static_cast<DWORD>(tempBuffer.size() - totalRead), &chunkRead, NULL);
                        if (!result || chunkRead == 0) break;
                        totalRead += chunkRead;
                    }
                    if (totalRead == tempBuffer.size()) {
                        m_frameBuffer->WriteFrame(tempBuffer.data(), tempBuffer.size());
                    } else {
                        m_frameBuffer->Clear();
                        break;
                    }
                }
            }
            CloseHandle(m_pipeHandle);
            m_pipeHandle = INVALID_HANDLE_VALUE;
        }
    }
}
