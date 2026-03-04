#include "NekoCamFilter.h"

#include "Filters.h"
#include "NekoCamPin.h"

CUnknown* WINAPI CVCamFilter::CreateInstance(LPUNKNOWN lpunk, HRESULT* phr) {
    CVCamFilter* pNewObject = new CVCamFilter(lpunk, phr);
    if (pNewObject == NULL) {
        if (phr) *phr = E_OUTOFMEMORY;
    }
    return pNewObject;
}

CVCamFilter::CVCamFilter(LPUNKNOWN lpunk, HRESULT* phr)
    : CSource(NAME("NekoCam Virtual Camera"), lpunk, CLSID_NekoCamFilter), m_pPin(nullptr) {
    m_frameBuffer = std::make_shared<FrameBuffer>(1280, 720, 1280 * 720 * 3 / 2);

    m_pipeReceiver = std::make_unique<NamedPipeReceiver>(L"\\\\.\\pipe\\NekoCamPipe", m_frameBuffer.get());
    m_pipeReceiver->Start();

    // Create the output pin
    m_pPin = new CVCamPin(phr, this, L"Out");
    if (m_pPin == nullptr) {
        if (phr) *phr = E_OUTOFMEMORY;
    }
}
