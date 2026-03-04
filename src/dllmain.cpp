#include <initguid.h>
#include <olectl.h>
#include <streams.h>

#include "Filters.h"
#include "NekoCamFilter.h"

#define FILTER_NAME L"NekoCam Virtual Camera"

const AMOVIESETUP_MEDIATYPE sudOpPinTypes = {&MEDIATYPE_Video, &MEDIASUBTYPE_None};

const AMOVIESETUP_PIN sudOutputPin = {
    L"Output",      // Obsolete, not used.
    FALSE,          // Is this pin rendered?
    TRUE,           // Is it an output pin?
    FALSE,          // Can the filter create zero instances?
    FALSE,          // Does the filter create multiple instances?
    nullptr,        // Obsolete.
    NULL,           // Obsolete.
    1,              // Number of media types.
    &sudOpPinTypes  // Pointer to media types.
};

const AMOVIESETUP_FILTER sudFilter = {
    &CLSID_NekoCamFilter,  // Filter CLSID
    FILTER_NAME,           // Filter name
    MERIT_DO_NOT_USE,      // Merit
    1,                     // Number of pins
    &sudOutputPin          // Pointer to pin information
};

// List of class IDs and creator functions for the class factory.
// BaseClasses will automatically use this array for DllGetClassObject and DllCanUnloadNow.
CFactoryTemplate g_Templates[] = {{FILTER_NAME, &CLSID_NekoCamFilter, CVCamFilter::CreateInstance, NULL, &sudFilter}};

int g_cTemplates = sizeof(g_Templates) / sizeof(g_Templates[0]);

// Registry setup magic
STDAPI DllRegisterServer() {
    HRESULT hr = AMovieDllRegisterServer2(TRUE);
    if (FAILED(hr)) {
        return hr;
    }

    IFilterMapper2* pFM2 = NULL;
    hr = CoCreateInstance(CLSID_FilterMapper2, NULL, CLSCTX_INPROC_SERVER, IID_IFilterMapper2, (void**)&pFM2);
    if (SUCCEEDED(hr)) {
        IMoniker* pMoniker = NULL;
        REGFILTER2 rf2;
        rf2.dwVersion = 1;
        rf2.cPins = 1;
        rf2.rgPins = &sudOutputPin;

        hr = pFM2->RegisterFilter(CLSID_NekoCamFilter, FILTER_NAME, &pMoniker, &CLSID_VideoInputDeviceCategory, NULL,
                                  &rf2);
        pFM2->Release();
    }
    return hr;
}

STDAPI DllUnregisterServer() {
    HRESULT hr = AMovieDllRegisterServer2(FALSE);
    if (FAILED(hr)) {
        return hr;
    }

    IFilterMapper2* pFM2 = NULL;
    hr = CoCreateInstance(CLSID_FilterMapper2, NULL, CLSCTX_INPROC_SERVER, IID_IFilterMapper2, (void**)&pFM2);
    if (SUCCEEDED(hr)) {
        hr = pFM2->UnregisterFilter(&CLSID_VideoInputDeviceCategory, 0, CLSID_NekoCamFilter);
        pFM2->Release();
    }
    return hr;
}

// Global entry point provided by BaseClasses dllentry.cpp, but we must export it.
extern "C" BOOL WINAPI DllEntryPoint(HINSTANCE, ULONG, LPVOID);

BOOL APIENTRY DllMain(HANDLE hModule, DWORD dwReason, LPVOID lpReserved) {
    return DllEntryPoint((HINSTANCE)hModule, dwReason, lpReserved);
}
