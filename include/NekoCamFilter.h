#pragma once
#include <streams.h>

class CVCamPin;

class CVCamFilter : public CSource {
public:
    static CUnknown* WINAPI CreateInstance(LPUNKNOWN lpunk, HRESULT* phr);

private:
    CVCamFilter(LPUNKNOWN lpunk, HRESULT* phr);

    CVCamPin* m_pPin;
};
