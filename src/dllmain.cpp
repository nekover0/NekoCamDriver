# Include standard windows and COM headers for the filter
#include <windows.h>

// COM global entry points (will be implemented in Phase 2)
STDAPI DllRegisterServer(void) {
    return S_OK;
}

STDAPI DllUnregisterServer() {
    return S_OK;
}
