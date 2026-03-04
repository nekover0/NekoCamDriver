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
    // Create the output pin
    m_pPin = new CVCamPin(phr, this, L"Out");
    if (m_pPin == nullptr) {
        if (phr) *phr = E_OUTOFMEMORY;
    }
}
