#pragma once
#include <streams.h>

#include <cstdint>
#include <string>
#include <vector>


class CVCamPin : public CSourceStream, public IAMStreamConfig, public IKsPropertySet {
public:
    CVCamPin(HRESULT* phr, CSource* pFilter, LPCWSTR pName);
    ~CVCamPin();

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv) override;

    HRESULT GetMediaType(int iPosition, CMediaType* pmt) override;
    HRESULT CheckMediaType(const CMediaType* pmt) override;
    HRESULT DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProperties) override;
    HRESULT FillBuffer(IMediaSample* pSample) override;

    // IAMStreamConfig
    HRESULT STDMETHODCALLTYPE SetFormat(AM_MEDIA_TYPE* pmt) override;
    HRESULT STDMETHODCALLTYPE GetFormat(AM_MEDIA_TYPE** ppmt) override;
    HRESULT STDMETHODCALLTYPE GetNumberOfCapabilities(int* piCount, int* piSize) override;
    HRESULT STDMETHODCALLTYPE GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) override;

    // IKsPropertySet
    HRESULT STDMETHODCALLTYPE Set(REFGUID guidPropSet, DWORD dwID, void* pInstanceData, DWORD cbInstanceData,
                                  void* pPropData, DWORD cbPropData) override;
    HRESULT STDMETHODCALLTYPE Get(REFGUID guidPropSet, DWORD dwPropID, void* pInstanceData, DWORD cbInstanceData,
                                  void* pPropData, DWORD cbPropData, DWORD* pcbReturned) override;
    HRESULT STDMETHODCALLTYPE QuerySupported(REFGUID guidPropSet, DWORD dwPropID, DWORD* pTypeSupport) override;

private:
    void EnsurePlaceholderFrame(int width, int height, const wchar_t* text);
    void LogCurrentMediaType(const char* stage, long bufferCount = 0, long bufferSize = 0) const;
    void ResetTimingState();
    void CaptureBufferedModeAsPending();
    void ApplyPendingModeIfInactive();
    HRESULT ApplyModeAsCurrentFormat(long width, long height, REFERENCE_TIME avgTimePerFrame);

    LONGLONG m_iFrameNumber = 0;
    bool m_hasProducerTimeBase = false;
    uint64_t m_producerTimeBase100ns = 0;
    uint64_t m_lastProducerTimestamp100ns = 0;
    uint64_t m_lastFrameSequence = 0;
    REFERENCE_TIME m_lastSampleStart = 0;
    long m_pendingModeWidth = 0;
    long m_pendingModeHeight = 0;
    REFERENCE_TIME m_pendingModeFrameDuration = 0;
    std::vector<uint8_t> m_noMediaFrame;
    std::vector<uint8_t> m_frameScratch;
    std::wstring m_placeholderText;
};
