#include "NekoCamPin.h"

#include <array>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "FormatConverter.h"
#include "NekoCamFilter.h"

#ifndef MEDIASUBTYPE_I420
const GUID MEDIASUBTYPE_I420 = {0x30323449, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
#endif

namespace {

struct VideoMode {
    LONG width;
    LONG height;
    REFERENCE_TIME avgTimePerFrame;
};

struct AdvertisedMediaType {
    VideoMode mode;
    const GUID* subtype;
    DWORD compression;
    WORD bitCount;
};

constexpr std::array<VideoMode, 3> kSupportedModes = {{
    {1920, 1080, 333333},
    {1280, 720, 333333},
    {1280, 720, 166667},
}};

constexpr size_t kSubtypesPerMode = 3;

const char* GetSubtypeName(const GUID& subtype) {
    if (subtype == MEDIASUBTYPE_NV12) {
        return "NV12";
    }
    if (subtype == MEDIASUBTYPE_I420) {
        return "I420";
    }
    if (subtype == MEDIASUBTYPE_YUY2) {
        return "YUY2";
    }

    return "UNKNOWN";
}

size_t GetCapabilityCount() {
    return kSupportedModes.size() * kSubtypesPerMode;
}

LONG CalculateImageSize(const AdvertisedMediaType& mediaType) {
    if (*mediaType.subtype == MEDIASUBTYPE_YUY2) {
        return mediaType.mode.width * mediaType.mode.height * 2;
    }

    return mediaType.mode.width * mediaType.mode.height * 3 / 2;
}

LONGLONG CalculateBitsPerSecond(const AdvertisedMediaType& mediaType) {
    const auto imageSize = static_cast<LONGLONG>(CalculateImageSize(mediaType));
    return imageSize * 8 * 10000000LL / mediaType.mode.avgTimePerFrame;
}

bool TryGetAdvertisedMediaType(int index, AdvertisedMediaType* advertisedMediaType) {
    if (index < 0 || index >= static_cast<int>(GetCapabilityCount()) || advertisedMediaType == nullptr) {
        return false;
    }

    const auto& mode = kSupportedModes[static_cast<size_t>(index) / kSubtypesPerMode];
    switch (index % static_cast<int>(kSubtypesPerMode)) {
        case 0:
            *advertisedMediaType = {mode, &MEDIASUBTYPE_NV12, MAKEFOURCC('N', 'V', '1', '2'), 12};
            return true;
        case 1:
            *advertisedMediaType = {mode, &MEDIASUBTYPE_I420, MAKEFOURCC('I', '4', '2', '0'), 12};
            return true;
        case 2:
            *advertisedMediaType = {mode, &MEDIASUBTYPE_YUY2, MAKEFOURCC('Y', 'U', 'Y', '2'), 16};
            return true;
        default:
            return false;
    }
}

bool TryGetAdvertisedMediaType(const CMediaType* pmt, AdvertisedMediaType* advertisedMediaType) {
    if (pmt == nullptr || pmt->formattype != FORMAT_VideoInfo || pmt->pbFormat == nullptr ||
        pmt->cbFormat < sizeof(VIDEOINFOHEADER) || advertisedMediaType == nullptr) {
        return false;
    }

    const auto* pvi = reinterpret_cast<const VIDEOINFOHEADER*>(pmt->pbFormat);
    for (int index = 0; index < static_cast<int>(GetCapabilityCount()); ++index) {
        AdvertisedMediaType candidate = {};
        if (!TryGetAdvertisedMediaType(index, &candidate)) {
            continue;
        }

        if (pmt->subtype == *candidate.subtype && pvi->bmiHeader.biWidth == candidate.mode.width &&
            pvi->bmiHeader.biHeight == candidate.mode.height && pvi->AvgTimePerFrame == candidate.mode.avgTimePerFrame) {
            *advertisedMediaType = candidate;
            return true;
        }
    }

    return false;
}

bool TryGetAdvertisedMediaType(long width, long height, REFERENCE_TIME avgTimePerFrame, const GUID& subtype,
                               AdvertisedMediaType* advertisedMediaType) {
    if (advertisedMediaType == nullptr) {
        return false;
    }

    for (int index = 0; index < static_cast<int>(GetCapabilityCount()); ++index) {
        AdvertisedMediaType candidate = {};
        if (!TryGetAdvertisedMediaType(index, &candidate)) {
            continue;
        }

        if (*candidate.subtype == subtype && candidate.mode.width == width && candidate.mode.height == height &&
            candidate.mode.avgTimePerFrame == avgTimePerFrame) {
            *advertisedMediaType = candidate;
            return true;
        }
    }

    return false;
}

}  // namespace

CVCamPin::CVCamPin(HRESULT* phr, CSource* pFilter, LPCWSTR pName)
    : CSourceStream(NAME("NekoCam Virtual Camera Pin"), phr, pFilter, pName) {
    EnsurePlaceholderFrame(1920, 1080, L"No input connected");
    GetMediaType(0, &m_mt);
}

CVCamPin::~CVCamPin() {}

void CVCamPin::ResetTimingState() {
    m_iFrameNumber = 0;
    m_hasProducerTimeBase = false;
    m_producerTimeBase100ns = 0;
    m_lastProducerTimestamp100ns = 0;
    m_lastFrameSequence = 0;
    m_lastSampleStart = 0;
}

void CVCamPin::CaptureBufferedModeAsPending() {
    auto* pvi = reinterpret_cast<VIDEOINFOHEADER*>(m_mt.Format());
    if (pvi == nullptr) {
        return;
    }

    CVCamFilter* pFilter = static_cast<CVCamFilter*>(m_pFilter);
    auto fb = pFilter->GetFrameBuffer();
    const long bufferedWidth = static_cast<long>(fb->GetWidth());
    const long bufferedHeight = static_cast<long>(fb->GetHeight());
    const REFERENCE_TIME bufferedFrameDuration = static_cast<REFERENCE_TIME>(fb->GetFrameDuration100ns());
    const bool modeChanged = bufferedWidth > 0 && bufferedHeight > 0 && bufferedFrameDuration > 0 &&
                             (bufferedWidth != pvi->bmiHeader.biWidth || bufferedHeight != pvi->bmiHeader.biHeight ||
                              bufferedFrameDuration != pvi->AvgTimePerFrame);

    if (!modeChanged) {
        return;
    }

    m_pendingModeWidth = bufferedWidth;
    m_pendingModeHeight = bufferedHeight;
    m_pendingModeFrameDuration = bufferedFrameDuration;
}

void CVCamPin::ApplyPendingModeIfInactive() {
    if (m_pFilter->IsActive()) {
        return;
    }

    if (m_pendingModeWidth <= 0 || m_pendingModeHeight <= 0 || m_pendingModeFrameDuration <= 0) {
        return;
    }

    if (SUCCEEDED(ApplyModeAsCurrentFormat(m_pendingModeWidth, m_pendingModeHeight, m_pendingModeFrameDuration))) {
        m_pendingModeWidth = 0;
        m_pendingModeHeight = 0;
        m_pendingModeFrameDuration = 0;
    }
}

void CVCamPin::LogCurrentMediaType(const char* stage, long bufferCount, long bufferSize) const {
    const auto* pvi = reinterpret_cast<const VIDEOINFOHEADER*>(m_mt.Format());
    if (pvi == nullptr) {
        return;
    }

    const double fps = pvi->AvgTimePerFrame > 0 ? 10000000.0 / static_cast<double>(pvi->AvgTimePerFrame) : 0.0;
    char message[256] = {};
    std::snprintf(message, sizeof(message),
                  "[NekoCam] %s subtype=%s size=%ldx%ld fps=%.2f buffers=%ld sampleBytes=%ld\n", stage,
                  GetSubtypeName(m_mt.subtype), pvi->bmiHeader.biWidth, pvi->bmiHeader.biHeight, fps, bufferCount,
                  bufferSize > 0 ? bufferSize : pvi->bmiHeader.biSizeImage);
    OutputDebugStringA(message);
}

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
    ResetTimingState();
    m_pendingModeWidth = 0;
    m_pendingModeHeight = 0;
    m_pendingModeFrameDuration = 0;
    LogCurrentMediaType("SetFormat");
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetFormat(AM_MEDIA_TYPE** ppmt) {
    ApplyPendingModeIfInactive();
    *ppmt = CreateMediaType(&m_mt);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetNumberOfCapabilities(int* piCount, int* piSize) {
    *piCount = static_cast<int>(GetCapabilityCount());
    *piSize = sizeof(VIDEO_STREAM_CONFIG_CAPS);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CVCamPin::GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) {
    AdvertisedMediaType advertisedMediaType = {};
    if (!TryGetAdvertisedMediaType(iIndex, &advertisedMediaType)) return E_INVALIDARG;

    CMediaType mt;
    HRESULT hr = GetMediaType(iIndex, &mt);
    if (FAILED(hr)) return hr;

    *ppmt = CreateMediaType(&mt);
    if (*ppmt == NULL) return E_OUTOFMEMORY;

    VIDEO_STREAM_CONFIG_CAPS* pvscc = (VIDEO_STREAM_CONFIG_CAPS*)pSCC;
    ZeroMemory(pvscc, sizeof(VIDEO_STREAM_CONFIG_CAPS));
    pvscc->guid = FORMAT_VideoInfo;
    pvscc->VideoStandard = AnalogVideo_None;
    pvscc->InputSize.cx = advertisedMediaType.mode.width;
    pvscc->InputSize.cy = advertisedMediaType.mode.height;
    pvscc->MinCroppingSize.cx = advertisedMediaType.mode.width;
    pvscc->MinCroppingSize.cy = advertisedMediaType.mode.height;
    pvscc->MaxCroppingSize.cx = advertisedMediaType.mode.width;
    pvscc->MaxCroppingSize.cy = advertisedMediaType.mode.height;
    pvscc->CropGranularityX = advertisedMediaType.mode.width;
    pvscc->CropGranularityY = advertisedMediaType.mode.height;
    pvscc->CropAlignX = 0;
    pvscc->CropAlignY = 0;
    pvscc->MinOutputSize.cx = advertisedMediaType.mode.width;
    pvscc->MinOutputSize.cy = advertisedMediaType.mode.height;
    pvscc->MaxOutputSize.cx = advertisedMediaType.mode.width;
    pvscc->MaxOutputSize.cy = advertisedMediaType.mode.height;
    pvscc->OutputGranularityX = 1;
    pvscc->OutputGranularityY = 1;
    pvscc->StretchTapsX = 0;
    pvscc->StretchTapsY = 0;
    pvscc->ShrinkTapsX = 0;
    pvscc->ShrinkTapsY = 0;
    pvscc->MinFrameInterval = advertisedMediaType.mode.avgTimePerFrame;
    pvscc->MaxFrameInterval = advertisedMediaType.mode.avgTimePerFrame;
    pvscc->MinBitsPerSecond = static_cast<LONG>(CalculateBitsPerSecond(advertisedMediaType));
    pvscc->MaxBitsPerSecond = static_cast<LONG>(CalculateBitsPerSecond(advertisedMediaType));

    return S_OK;
}

void CVCamPin::EnsurePlaceholderFrame(int width, int height, const wchar_t* text) {
    if (text == nullptr) {
        text = L"No input connected";
    }

    if (m_noMediaFrame.size() == static_cast<size_t>(width * height * 3 / 2) && m_placeholderText == text) {
        return;
    }

    m_placeholderText = text;
    m_noMediaFrame.resize(width * height * 3 / 2);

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

    DrawTextW(hdc, m_placeholderText.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_WORDBREAK);

    SelectObject(hdc, hOldFont);
    DeleteObject(hFont);

    // Convert the 32-bit GDI output to NV12
    FormatConverter::ARGBToNV12(static_cast<const uint8_t*>(pBits), width * 4, 
                                m_noMediaFrame.data(), width, 
                                m_noMediaFrame.data() + (width * height), width, 
                                width, height);

    SelectObject(hdc, hOld);
    DeleteObject(hbm);
    DeleteDC(hdc);
}

HRESULT CVCamPin::GetMediaType(int iPosition, CMediaType* pmt) {
    if (iPosition < 0) return E_INVALIDARG;

    ApplyPendingModeIfInactive();

    std::array<int, kSupportedModes.size()> modeOrder = {0, 1, 2};
    const auto* currentVideoInfo = reinterpret_cast<const VIDEOINFOHEADER*>(m_mt.Format());
    if (currentVideoInfo != nullptr) {
        for (size_t modeIndex = 0; modeIndex < kSupportedModes.size(); ++modeIndex) {
            if (kSupportedModes[modeIndex].width == currentVideoInfo->bmiHeader.biWidth &&
                kSupportedModes[modeIndex].height == currentVideoInfo->bmiHeader.biHeight &&
                kSupportedModes[modeIndex].avgTimePerFrame == currentVideoInfo->AvgTimePerFrame) {
                std::swap(modeOrder[0], modeOrder[modeIndex]);
                break;
            }
        }
    }

    if (iPosition >= static_cast<int>(GetCapabilityCount())) return VFW_S_NO_MORE_ITEMS;

    const int modeIndex = modeOrder[static_cast<size_t>(iPosition) / kSubtypesPerMode];
    const int remappedIndex = modeIndex * static_cast<int>(kSubtypesPerMode) + (iPosition % static_cast<int>(kSubtypesPerMode));

    AdvertisedMediaType advertisedMediaType = {};
    if (!TryGetAdvertisedMediaType(remappedIndex, &advertisedMediaType)) return VFW_S_NO_MORE_ITEMS;

    pmt->SetType(&MEDIATYPE_Video);
    pmt->SetFormatType(&FORMAT_VideoInfo);

    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)pmt->AllocFormatBuffer(sizeof(VIDEOINFOHEADER));
    if (pvi == nullptr) return E_OUTOFMEMORY;

    ZeroMemory(pvi, sizeof(VIDEOINFOHEADER));
    pvi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    pvi->bmiHeader.biWidth = advertisedMediaType.mode.width;
    pvi->bmiHeader.biHeight = advertisedMediaType.mode.height;
    pvi->bmiHeader.biPlanes = 1;
    pvi->AvgTimePerFrame = advertisedMediaType.mode.avgTimePerFrame;
    pmt->SetSubtype(advertisedMediaType.subtype);
    pvi->bmiHeader.biBitCount = advertisedMediaType.bitCount;
    pvi->bmiHeader.biCompression = advertisedMediaType.compression;
    pvi->bmiHeader.biSizeImage = CalculateImageSize(advertisedMediaType);

    pmt->SetSampleSize(pvi->bmiHeader.biSizeImage);
    return S_OK;
}

HRESULT CVCamPin::CheckMediaType(const CMediaType* pmt) {
    if (pmt == nullptr) return E_POINTER;
    if (pmt->majortype != MEDIATYPE_Video) return VFW_E_TYPE_NOT_ACCEPTED;
    if (pmt->formattype != FORMAT_VideoInfo || pmt->pbFormat == nullptr || pmt->cbFormat < sizeof(VIDEOINFOHEADER)) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

    AdvertisedMediaType advertisedMediaType = {};
    if (!TryGetAdvertisedMediaType(pmt, &advertisedMediaType)) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

    return S_OK;
}

HRESULT CVCamPin::DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProperties) {
    CAutoLock filterLock(m_pFilter->pStateLock());
    HRESULT hr = NOERROR;

    VIDEOINFOHEADER* pvi = (VIDEOINFOHEADER*)m_mt.Format();
    pProperties->cBuffers = 3;
    pProperties->cbBuffer = pvi->bmiHeader.biSizeImage;

    ALLOCATOR_PROPERTIES Actual;
    hr = pAlloc->SetProperties(pProperties, &Actual);
    if (FAILED(hr)) return hr;

    if (Actual.cbBuffer < pProperties->cbBuffer) {
        return E_FAIL;
    }

    LogCurrentMediaType("DecideBufferSize", Actual.cBuffers, Actual.cbBuffer);
    return S_OK;
}

HRESULT CVCamPin::ApplyModeAsCurrentFormat(long width, long height, REFERENCE_TIME avgTimePerFrame) {
    AdvertisedMediaType advertisedMediaType = {};
    if (!TryGetAdvertisedMediaType(width, height, avgTimePerFrame, m_mt.subtype, &advertisedMediaType)) {
        return VFW_E_TYPE_NOT_ACCEPTED;
    }

    CMediaType requestedType;
    HRESULT hr = GetMediaType(0, &requestedType);
    if (FAILED(hr)) {
        return hr;
    }

    VIDEOINFOHEADER* requestedVideoInfo = reinterpret_cast<VIDEOINFOHEADER*>(requestedType.Format());
    if (requestedVideoInfo == nullptr) {
        return E_UNEXPECTED;
    }

    requestedType.SetSubtype(advertisedMediaType.subtype);
    requestedVideoInfo->bmiHeader.biWidth = width;
    requestedVideoInfo->bmiHeader.biHeight = height;
    requestedVideoInfo->AvgTimePerFrame = avgTimePerFrame;
    requestedVideoInfo->bmiHeader.biBitCount = advertisedMediaType.bitCount;
    requestedVideoInfo->bmiHeader.biCompression = advertisedMediaType.compression;
    requestedVideoInfo->bmiHeader.biSizeImage = CalculateImageSize(advertisedMediaType);
    requestedType.SetSampleSize(requestedVideoInfo->bmiHeader.biSizeImage);

    m_mt = requestedType;
    ResetTimingState();
    EnsurePlaceholderFrame(width, height, L"No input connected");
    LogCurrentMediaType("ApplyPendingMode");
    return S_OK;
}

HRESULT CVCamPin::FillBuffer(IMediaSample* pSample) {
    long cbData;
    BYTE* pData;
    auto* pvi = reinterpret_cast<VIDEOINFOHEADER*>(m_mt.Format());
    if (pvi == nullptr) {
        return E_UNEXPECTED;
    }

    const int width = pvi->bmiHeader.biWidth;
    const int height = pvi->bmiHeader.biHeight;
    const REFERENCE_TIME frameDuration = pvi->AvgTimePerFrame;

    CaptureBufferedModeAsPending();

    CVCamFilter* pFilter = static_cast<CVCamFilter*>(m_pFilter);
    auto fb = pFilter->GetFrameBuffer();

    pSample->GetPointer(&pData);
    cbData = pSample->GetSize();

    const GUID& subtype = m_mt.subtype;
    uint64_t producerTimestamp100ns = 0;
    uint64_t frameSequence = 0;

    bool hasData = false;
    if (subtype == MEDIASUBTYPE_NV12) {
        hasData = fb->ReadFrame(pData, static_cast<size_t>(cbData), width, height, &producerTimestamp100ns, &frameSequence);
    } else {
        if (m_frameScratch.size() != static_cast<size_t>(width * height * 3 / 2)) {
            m_frameScratch.resize(static_cast<size_t>(width * height * 3 / 2));
        }
        hasData = fb->ReadFrame(m_frameScratch.data(), m_frameScratch.size(), width, height, &producerTimestamp100ns,
                                &frameSequence);
    }

    if (hasData) {
        if (subtype == MEDIASUBTYPE_I420) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_u = pData + (width * height);
            int dst_stride_u = width / 2;
            uint8_t* dst_v = pData + (width * height) + (width * height / 4);
            int dst_stride_v = width / 2;

            FormatConverter::NV12ToI420(m_frameScratch.data(), width, m_frameScratch.data() + (width * height), width,
                                        dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v, dst_stride_v, width, height);
        } else if (subtype == MEDIASUBTYPE_YUY2) {
            uint8_t* dst_yuy2 = pData;
            int dst_stride_yuy2 = width * 2;

            FormatConverter::NV12ToYUY2(m_frameScratch.data(), width, m_frameScratch.data() + (width * height), width,
                                        dst_yuy2, dst_stride_yuy2, width, height);
        }
    } else {
        const bool hasPendingModeChange = m_pendingModeWidth > 0 && m_pendingModeHeight > 0 &&
                                          m_pendingModeFrameDuration > 0;
        EnsurePlaceholderFrame(
            width, height,
            hasPendingModeChange ? L"Resolution changed, please change the resolution" : L"No input connected");

        if (subtype == MEDIASUBTYPE_NV12) {
            std::memcpy(pData, m_noMediaFrame.data(), cbData);
        } else if (subtype == MEDIASUBTYPE_I420) {
            uint8_t* dst_y = pData;
            int dst_stride_y = width;
            uint8_t* dst_u = pData + (width * height);
            int dst_stride_u = width / 2;
            uint8_t* dst_v = pData + (width * height) + (width * height / 4);
            int dst_stride_v = width / 2;

            FormatConverter::NV12ToI420(m_noMediaFrame.data(), width, m_noMediaFrame.data() + (width * height), width,
                                        dst_y, dst_stride_y, dst_u, dst_stride_u, dst_v, dst_stride_v, width, height);
        } else if (subtype == MEDIASUBTYPE_YUY2) {
            uint8_t* dst_yuy2 = pData;
            int dst_stride_yuy2 = width * 2;

            FormatConverter::NV12ToYUY2(m_noMediaFrame.data(), width, m_noMediaFrame.data() + (width * height), width,
                                        dst_yuy2, dst_stride_yuy2, width, height);
        }
    }

    REFERENCE_TIME rtStart = m_iFrameNumber * frameDuration;
    if (hasData) {
        const bool hasFreshFrame = frameSequence != 0 && frameSequence != m_lastFrameSequence;
        if (hasFreshFrame && producerTimestamp100ns != 0) {
            if (!m_hasProducerTimeBase) {
                m_hasProducerTimeBase = true;
                m_producerTimeBase100ns = producerTimestamp100ns;
                rtStart = 0;
            } else if (producerTimestamp100ns > m_producerTimeBase100ns) {
                rtStart = static_cast<REFERENCE_TIME>(producerTimestamp100ns - m_producerTimeBase100ns);
            }

            if (producerTimestamp100ns <= m_lastProducerTimestamp100ns || rtStart <= m_lastSampleStart) {
                rtStart = m_lastSampleStart + 1;
            }

            m_lastProducerTimestamp100ns = producerTimestamp100ns;
            m_lastFrameSequence = frameSequence;
        } else if (m_iFrameNumber > 0) {
            rtStart = m_lastSampleStart + frameDuration;
        }
    } else if (m_iFrameNumber > 0) {
        rtStart = m_lastSampleStart + frameDuration;
    }

    REFERENCE_TIME rtStop = rtStart + frameDuration;
    pSample->SetTime(&rtStart, &rtStop);
    m_lastSampleStart = rtStart;

    m_iFrameNumber++;
    pSample->SetSyncPoint(TRUE);

    return S_OK;
}
