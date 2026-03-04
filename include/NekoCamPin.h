#pragma once
#include <streams.h>

class CVCamPin : public CSourceStream {
public:
    CVCamPin(HRESULT* phr, CSource* pFilter, LPCWSTR pName);
    ~CVCamPin();

    HRESULT GetMediaType(int iPosition, CMediaType* pmt) override;
    HRESULT CheckMediaType(const CMediaType* pmt) override;
    HRESULT DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProperties) override;
    HRESULT FillBuffer(IMediaSample* pSample) override;

private:
    int m_iFrameNumber = 0;
};
