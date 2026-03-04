#include "NekoCamPin.h"

#include <vector>

#include "FormatConverter.h"
#include "NekoCamFilter.h"


CVCamPin::CVCamPin(HRESULT* phr, CSource* pFilter, LPCWSTR pName)
    : CSourceStream(NAME("NekoCam Virtual Camera Pin"), phr, pFilter, pName) {}

CVCamPin::~CVCamPin() {}

HRESULT CVCamPin::GetMediaType(int iPosition, CMediaType* pmt) {
    if (iPosition < 0) return E_INVALIDARG;
    if (iPosition > 0) return VFW_S_NO_MORE_ITEMS;

    // Define NV12 type as a 720p 30fps default for now
    pmt->SetType(&MEDIATYPE_Video);
    pmt->SetSubtype(&MEDIASUBTYPE_NV12);
    pmt->SetFormatType(&FORMAT_VideoInfo);

    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER));
    if (pvi == nullptr) return E_OUTOFMEMORY;

    ZeroMemory(pvi, sizeof(VIDEOINFOHEADER));
    pvi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    pvi->bmiHeader.biWidth = 1280;
    pvi->bmiHeader.biHeight = 720;
    pvi->bmiHeader.biPlanes = 1;
    pvi->bmiHeader.biBitCount = 12;  // NV12
    pvi->bmiHeader.biCompression = MAKEFOURCC('N', 'V', '1', '2');
    pvi->bmiHeader.biSizeImage = 1280 * 720 * 3 / 2;
    pvi->AvgTimePerFrame = 333333;  // 30 fps

    pmt->SetSampleSize(pvi->bmiHeader.biSizeImage);
    return S_OK;
}

HRESULT CVCamPin::CheckMediaType(const CMediaType* pmt) {
    if (pmt->majortype != MEDIATYPE_Video) return VFW_E_TYPE_NOT_ACCEPTED;
    if (pmt->subtype != MEDIASUBTYPE_NV12) return VFW_E_TYPE_NOT_ACCEPTED;
    return S_OK;
}

HRESULT CVCamPin::DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProperties) {
    CAutoLock filterLock(m_pFilter->pStateLock());
    HRESULT hr = NOERROR;

    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)m_mt.Format();
    pProperties->cBuffers = 1;
    pProperties->cbBuffer = pvi->bmiHeader.biSizeImage;

    ALLOCATOR_PROPERTIES Actual;
    hr = pAlloc->SetProperties(pProperties, &Actual);
    if (FAILED(hr)) return hr;

    if (Actual.cbBuffer < pProperties->cbBuffer) {
        return E_FAIL;
    }
    return S_OK;
}

HRESULT CVCamPin::FillBuffer(IMediaSample* pSample) {
    long cbData;
    BYTE* pData;

    pSample->GetPointer(&pData);
    cbData = pSample->GetSize();

    CVCamFilter* pFilter = static_cast<CVCamFilter*>(m_pFilter);
    auto fb = pFilter->GetFrameBuffer();

    int width = static_cast<int>(fb->GetWidth());
    int height = static_cast<int>(fb->GetHeight());

    std::vector<uint8_t> argbData(fb->GetBufferSize());
    bool hasData = fb->ReadFrame(argbData.data(), argbData.size());

    if (hasData) {
        uint8_t* dst_y = pData;
        int dst_stride_y = width;
        uint8_t* dst_uv = pData + (width * height);
        int dst_stride_uv = width;

        FormatConverter::ARGBToNV12(argbData.data(), width * 4, dst_y, dst_stride_y, dst_uv, dst_stride_uv, width,
                                    height);
    } else {
        for (long i = 0; i < cbData; i++) {
            pData[i] = (i < (width * height)) ? 16 : 128;
        }
    }

    REFERENCE_TIME rtStart = m_iFrameNumber * 333333;
    REFERENCE_TIME rtStop = rtStart + 333333;
    pSample->SetTime(&rtStart, &rtStop);

    m_iFrameNumber++;
    pSample->SetSyncPoint(TRUE);

    return S_OK;
}
