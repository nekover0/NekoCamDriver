#pragma once
#include <streams.h>

#include <memory>

#include "FrameBuffer.h"
#include "SharedMemoryReceiver.h"


class CVCamPin;

class CVCamFilter : public CSource {
public:
    static CUnknown* WINAPI CreateInstance(LPUNKNOWN lpunk, HRESULT* phr);

    std::shared_ptr<FrameBuffer> GetFrameBuffer() { return m_frameBuffer; }

private:
    CVCamFilter(LPUNKNOWN lpunk, HRESULT* phr);

    CVCamPin* m_pPin;
    std::shared_ptr<FrameBuffer> m_frameBuffer;
    std::unique_ptr<SharedMemoryReceiver> m_sharedMemoryReceiver;
};
