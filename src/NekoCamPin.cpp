#include "NekoCamPin.h"

#include <vector>

#include "FormatConverter.h"
#include "NekoCamFilter.h"

#ifndef MEDIASUBTYPE_I420
const GUID MEDIASUBTYPE_I420 = {0x30323449, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
#endif

CVCamPin::CVCamPin(HRESULT* phr, CSource* pFilter, LPCWSTR pName)
    : CSourceStream(NAME("NekoCam Virtual Camera Pin"), phr, pFilter, pName) {
    GenerateNoMediaFrame(1280, 720);
}

CVCamPin::~CVCamPin() {}

STDMETHODIMP CVCamPin::NonDelegatingQueryInterface(REFIID riid, void** ppv) {
    if (riid == IID_IAMStreamConfig) {
        return GetInterface(static_cast<IAMStreamConfig*>(this), ppv);
    } else if (riid == IID_IKsPropertySet) {
        return GetInterface(static_cast<IKsPropertySet*>(this), ppv);
    }
    return CSourceStream::NonDelegatingQueryInterface(riid, ppv);
}

// IKsPropertySet implementation
HRESULT STDMETHODCALLTYPE CVCamPin::Set(REFGUID guidPropSet, DWORD dwID, void* pInstanceData, DWORD cbInstanceData,
                                        void* pPropData, DWORD cbPropData) {
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CVCamPin::Get(REFGUID guidPropSet, DWORD dwPropID, void* pInstanceData, DWORD cbInstanceData,
                                        void* pPropData, DWORD cbPropData, DWORD* pcbReturned) {
    if (guidPropSet != AMPROPSETID_Pin) return E_PROP_SET_UNSUPPORTED;
    if (dwPropID != AMPROPERTY_PIN_CATEGORY) return E_PROP_ID_UNSUPPORTED;
    if (pPropData == NULL && pcbReturned == NULL) return E_POINTER;

    if (pcbReturned) *pcbReturned = sizeof(GUID);
    if (pPropData == NULL) return S_OK;

    if (cbPropData < sizeof(GUID)) return E_UNEXPECTED;

    *(GUID*)pPropData = PIN_CATEGORY_CAPTURE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::QuerySupported(REFGUID guidPropSet, DWORD dwPropID, DWORD* pTypeSupport) {
    if (guidPropSet != AMPROPSETID_Pin) return E_PROP_SET_UNSUPPORTED;
    if (dwPropID != AMPROPERTY_PIN_CATEGORY) return E_PROP_ID_UNSUPPORTED;

    if (pTypeSupport) *pTypeSupport = KSPROPERTY_SUPPORT_GET;
    return S_OK;
}

// IAMStreamConfig implementation
HRESULT STDMETHODCALLTYPE CVCamPin::SetFormat(AM_MEDIA_TYPE* pmt) {
    if (pmt == NULL) return E_POINTER;
    if (m_pFilter->IsActive()) return VFW_E_WRONG_STATE;

    CMediaType mt(*pmt);
    HRESULT hr = CheckMediaType(&mt);
    if (FAILED(hr)) return hr;

    m_mt = mt;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetFormat(AM_MEDIA_TYPE** ppmt) {
    *ppmt = CreateMediaType(&m_mt);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetNumberOfCapabilities(int* piCount, int* piSize) {
    *piCount = 3;
    *piSize = sizeof(VIDEO_STREAM_CONFIG_CAPS);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) {
    if (iIndex < 0 || iIndex >= 3) return E_INVALIDARG;

    CMediaType mt;
    HRESULT hr = GetMediaType(iIndex, &mt);
    if (FAILED(hr)) return hr;

    *ppmt = CreateMediaType(&mt);
    if (*ppmt == NULL) return E_OUTOFMEMORY;

    VIDEO_STREAM_CONFIG_CAPS* pvscc = (VIDEO_STREAM_CONFIG_CAPS*)pSCC;
    ZeroMemory(pvscc, sizeof(VIDEO_STREAM_CONFIG_CAPS));
    pvscc->guid = FORMAT_VideoInfo;
    pvscc->VideoStandard = AnalogVideo_None;
    pvscc->InputSize.cx = 1280;
    pvscc->InputSize.cy = 720;
    pvscc->MinCroppingSize.cx = 1280;
    pvscc->MinCroppingSize.cy = 720;
    pvscc->MaxCroppingSize.cx = 1280;
    pvscc->MaxCroppingSize.cy = 720;
    pvscc->CropGranularityX = 1280;
    pvscc->CropGranularityY = 720;
    pvscc->CropAlignX = 0;
    pvscc->CropAlignY = 0;
    pvscc->MinOutputSize.cx = 1280;
    pvscc->MinOutputSize.cy = 720;
    pvscc->MaxOutputSize.cx = 1280;
    pvscc->MaxOutputSize.cy = 720;
    pvscc->OutputGranularityX = 1;
    pvscc->OutputGranularityY = 1;
    pvscc->StretchTapsX = 0;
    pvscc->StretchTapsY = 0;
    pvscc->ShrinkTapsX = 0;
    pvscc->ShrinkTapsY = 0;
    pvscc->MinFrameInterval = 333333; // 30 fps
    pvscc->MaxFrameInterval = 333333; // 30 fps
    pvscc->MinBitsPerSecond = 1280 * 720 * 30 * 12; // Approximation
    pvscc->MaxBitsPerSecond = 1280 * 720 * 30 * 16;

    return S_OK;
}

void CVCamPin::GenerateNoMediaFrame(int width, int height) {
    m_noMediaFrame.resize(width * height * 4);

    HDC hdc = CreateCompatibleDC(NULL);
    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    if (!hbm) {
        DeleteDC(hdc);
        return;
    }

    HGDIOBJ hOld = SelectObject(hdc, hbm);

    RECT rc = {0, 0, width, height};
    HBRUSH hBrush = CreateSolidBrush(RGB(30, 30, 30));
    FillRect(hdc, &rc, hBrush);
    DeleteObject(hBrush);

    HFONT hFont = CreateFontW(-80, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Arial");

    HFONT hOldFont = (HFONT)SelectObject(hdc, hFont);
    SetTextColor(hdc, RGB(200, 200, 200));
    SetBkMode(hdc, TRANSPARENT);

    LPCWSTR text = L"NekoCam: No Media Connected";
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, hOldFont);
    DeleteObject(hFont);

    memcpy(m_noMediaFrame.data(), pBits, width * height * 4);

    SelectObject(hdc, hOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

HRESULT CVCamPin::GetMediaType(int iPosition, CMediaType* pmt) {
    if (iPosition < 0) return E_INVALIDARG;
    if (iPosition > 2) return VFW_S_NO_MORE_ITEMS;

    // Define NV12 type as a 720p 30fps default for now
    pmt->SetType(&MEDIATYPE_Video);
    pmt->SetFormatType(&FORMAT_VideoInfo);

    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER));
    if (pvi == nullptr) return E_OUTOFMEMORY;

    ZeroMemory(pvi, sizeof(VIDEOINFOHEADER));
    pvi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    pvi->bmiHeader.biWidth = 1280;
    pvi->bmiHeader.biHeight = 720;
    pvi->bmiHeader.biPlanes = 1;
    pvi->AvgTimePerFrame = 333333;  // 30 fps

    if (iPosition == 0) {
        pmt->SetSubtype(&MEDIASUBTYPE_NV12);
        pvi->bmiHeader.biBitCount = 12;
        pvi->bmiHeader.biCompression = MAKEFOURCC('N', 'V', '1', '2');
        pvi->bmiHeader.biSizeImage = 1280 * 720 * 3 / 2;
    } else if (iPosition == 1) {
        pmt->SetSubtype(&MEDIASUBTYPE_I420);
        pvi->bmiHeader.biBitCount = 12;
        pvi->bmiHeader.biCompression = MAKEFOURCC('I', '4', '2', '0');
        pvi->bmiHeader.biSizeImage = 1280 * 720 * 3 / 2;
    } else if (iPosition == 2) {
        pmt->SetSubtype(&MEDIASUBTYPE_YUY2);
        pvi->bmiHeader.biBitCount = 16;
        pvi->bmiHeader.biCompression = MAKEFOURCC('Y', 'U', 'Y', '2');
        pvi->bmiHeader.biSizeImage = 1280 * 720 * 2;
    }

    pmt->SetSampleSize(pvi->bmiHeader.biSizeImage);
    return S_OK;
}

HRESULT CVCamPin::CheckMediaType(const CMediaType* pmt) {
    if (pmt == nullptr) return E_POINTER;
    if (pmt->majortype != MEDIATYPE_Video) return VFW_E_TYPE_NOT_ACCEPTED;
    if (pmt->subtype != MEDIASUBTYPE_NV12 && pmt->subtype != MEDIASUBTYPE_I420 && pmt->subtype != MEDIASUBTYPE_YUY2) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }
    if (pmt->formattype != FORMAT_VideoInfo || pmt->pbFormat == nullptr || pmt->cbFormat < sizeof(VIDEOINFOHEADER)) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }
    
    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)pmt->pbFormat;
    if (pvi->bmiHeader.biWidth != 1280 || pvi->bmiHeader.biHeight != 720) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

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
        const GUID& subtype = m_mt.subtype;

        if (subtype == MEDIASUBTYPE_NV12) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_uv = pData + (width * height);
            int dst_stride_uv = width;

            FormatConverter::ARGBToNV12(argbData.data(), width * 4, dst_y, dst_stride_y, dst_uv, dst_stride_uv, width,
                                        height);
        } else if (subtype == MEDIASUBTYPE_I420) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_u = pData + (width * height);
            int dst_stride_u = width / 2;
            uint8_t* dst_v = pData + (width * height) + (width * height / 4);
            int dst_stride_v = width / 2;

            FormatConverter::ARGBToI420(argbData.data(), width * 4, dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v,
                                        dst_stride_v, width, height);
        } else if (subtype == MEDIASUBTYPE_YUY2) {
            uint8_t* dst_yuy2 = pData;
            int dst_stride_yuy2 = width * 2;

            FormatConverter::ARGBToYUY2(argbData.data(), width * 4, dst_yuy2, dst_stride_yuy2, width, height);
        }
    } else {
        if (m_noMediaFrame.size() != static_cast<size_t>(width * height * 4)) {
            GenerateNoMediaFrame(width, height);
        }

        const GUID& subtype = m_mt.subtype;

        if (subtype == MEDIASUBTYPE_NV12) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_uv = pData + (width * height);
            int dst_stride_uv = width;

            FormatConverter::ARGBToNV12(m_noMediaFrame.data(), width * 4, dst_y, dst_stride_y, dst_uv, dst_stride_uv,
                                        width, height);
        } else if (subtype == MEDIASUBTYPE_I420) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_u = pData + (width * height);
            int dst_stride_u = width / 2;
            uint8_t* dst_v = pData + (width * height) + (width * height / 4);
            int dst_stride_v = width / 2;

            FormatConverter::ARGBToI420(m_noMediaFrame.data(), width * 4, dst_y, dst_stride_y, dst_u, dst_stride_u,
                                        dst_v, dst_stride_v, width, height);
        } else if (subtype == MEDIASUBTYPE_YUY2) {
            uint8_t* dst_yuy2 = pData;
            int dst_stride_yuy2 = width * 2;

            FormatConverter::ARGBToYUY2(m_noMediaFrame.data(), width * 4, dst_yuy2, dst_stride_yuy2, width, height);
        }
    }

    REFERENCE_TIME rtStart = m_iFrameNumber * 333333;
    REFERENCE_TIME rtStop = rtStart + 333333;
    pSample->SetTime(&rtStart, &rtStop);

    m_iFrameNumber++;
    pSample->SetSyncPoint(TRUE);

    return S_OK;
}
