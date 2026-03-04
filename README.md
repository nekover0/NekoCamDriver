# NekoCam Virtual Camera Driver

A lightweight DirectShow virtual camera driver for Windows that receives video frames over a Named Pipe and exposes them as a standard webcam device to any application (OBS Studio, Discord, Google Meet, Zoom, etc.).

> **Use Case:** Turn your phone into a wireless webcam — stream camera frames from an Android/iOS companion app to this driver over LAN or USB, and it appears as a native camera on your PC.

## Architecture

```
┌──────────────┐    Network/USB     ┌──────────────────┐   Named Pipe    ┌─────────────────────┐
│  Phone App   │ ──────────────────>│  Desktop App     │ ──────────────> │  NekoCam Driver     │
│  (Camera)    │   H.264 / MJPEG   │  (C# / Avalonia) │    NV12 Raw     │  (DirectShow .ax)   │
└──────────────┘                    └──────────────────┘                 └─────────┬───────────┘
                                                                                  │
                                                                     ┌────────────┼────────────┐
                                                                     │            │            │
                                                                   NV12         I420         YUY2
                                                                     │            │            │
                                                                     ▼            ▼            ▼
                                                                  OBS Studio   Discord   Google Meet
```

### Data Flow

1. **Phone → Desktop App**: Compressed stream (H.264/MJPEG) over Wi-Fi or USB ADB.
2. **Desktop App → Driver**: Decoded **NV12** frames (12 bpp, ~62.5% smaller than ARGB) sent via Named Pipe `\\.\pipe\NekoCamPipe`.
3. **Driver → Consumer Apps**: The driver negotiates the best format with the requesting application:
   - **NV12** → Zero-copy `memcpy` (fastest path, preferred by most modern apps)
   - **I420** → Direct `libyuv::NV12ToI420` conversion
   - **YUY2** → Two-step `NV12 → I420 → YUY2` via libyuv

## Project Structure

```
NekoCamDriver/
├── CMakeLists.txt              # Root build config (C++20, static CRT, FetchContent)
├── include/
│   ├── Filters.h               # COM GUIDs for the DirectShow filter
│   ├── FormatConverter.h        # Color space conversion API (ARGB↔NV12↔I420↔YUY2)
│   ├── FrameBuffer.h           # Thread-safe double buffer for IPC frames
│   ├── NamedPipeReceiver.h     # Named Pipe client (reads NV12 from producer)
│   ├── NekoCamFilter.h         # DirectShow CSource filter
│   └── NekoCamPin.h            # DirectShow CSourceStream pin
├── src/
│   ├── CMakeLists.txt          # Driver library build target (.ax)
│   ├── dllmain.cpp             # COM exports & DllRegisterServer
│   ├── FormatConverter.cpp     # libyuv wrapper implementations
│   ├── FrameBuffer.cpp         # Mutex-guarded frame storage
│   ├── NamedPipeReceiver.cpp   # Pipe read loop with auto-reconnect
│   ├── NekoCamFilter.cpp       # Filter initialization & FrameBuffer ownership
│   ├── NekoCamPin.cpp          # FillBuffer, media type negotiation, "No Media" screen
│   └── NekoCamDriver.def       # DLL export definitions
├── tests/
│   ├── CMakeLists.txt          # Test targets (GTest + MockProducer)
│   ├── test_main.cpp           # Unit tests for FrameBuffer & FormatConverter
│   └── mock_producer.cpp       # Simulated frame producer (sends NV12 over pipe)
└── third_party/
    └── baseclasses/            # Microsoft DirectShow BaseClasses (strmbase)
```

## Prerequisites

| Tool | Version | Notes |
|------|---------|-------|
| **CMake** | ≥ 3.25 | Build system generator |
| **Visual Studio** | 2022 / 2026 | MSVC compiler with C++20 support |
| **Windows SDK** | 10.0+ | Required for DirectShow headers |

> All other dependencies (**Google Test**, **libyuv**) are automatically fetched by CMake via `FetchContent`.

## Build

```powershell
# Configure (generates VS solution)
cmake -B build -G "Visual Studio 18 2026" -A x64

# Build Debug
cmake --build build --config Debug

# Build Release
cmake --build build --config Release
```

**Output files:**
- `build/src/Debug/NekoCamDriver.ax` — The DirectShow filter DLL
- `build/tests/Debug/NekoCamTests.exe` — Unit test runner
- `build/tests/Debug/NekoCamMockProducer.exe` — Mock frame producer

## Register the Driver

> [ATTTENTION] **Requires Administrator privileges.**

```powershell
# Register
regsvr32 build\src\Debug\NekoCamDriver.ax

# Unregister
regsvr32 /u build\src\Debug\NekoCamDriver.ax
```

After registration, "**NekoCam Virtual Camera**" will appear in any application's camera device list.

## Usage

### Quick Test with MockProducer

1. Register the driver (see above).
2. Open OBS Studio (or any camera app) and select **NekoCam Virtual Camera**.
3. Run the mock producer:

```powershell
.\build\tests\Debug\NekoCamMockProducer.exe
```

You should see a moving red rectangle on a cycling blue background in OBS.

### Integration with Your Own Producer

Send raw **NV12** frames (1280×720, `width * height * 3 / 2` bytes per frame) to the Named Pipe:

```
\\.\pipe\NekoCamPipe
```

**NV12 Layout** (for a single frame):
```
[Y plane: width × height bytes] [UV plane: width × height/2 bytes (interleaved U,V)]
```

The driver will automatically display a "**NekoCam: No Media Connected**" placeholder screen when no producer is connected.

## Testing

```powershell
# Run all unit tests
cmake --build build --config Debug
.\build\tests\Debug\NekoCamTests.exe
```

**Test Coverage:**
| Suite | Tests | What it verifies |
|-------|-------|------------------|
| `FrameBufferTest` | 2 | Initialization, write/read/clear lifecycle, persistent frame retention |
| `FormatConverterTest` | 3 | ARGB→I420, ARGB→NV12, ARGB→YUY2 color accuracy (BT.601 tolerances) |

Memory leak detection is enabled automatically via MSVC CRT debug heap (`_CrtSetDbgFlag`).

## Output Formats

| Format | Bits/Pixel | Layout | Best For |
|--------|-----------|--------|----------|
| **NV12** | 12 | Y plane + interleaved UV | Modern apps (Media Foundation, OBS) |
| **I420** | 12 | Y + U + V separate planes | Cross-platform compatibility |
| **YUY2** | 16 | Interleaved YUYV | Legacy DirectShow applications |

## Key Design Decisions

- **NV12 as IPC format**: Reduces Named Pipe bandwidth by **62.5%** compared to ARGB (1.5 vs 4 bytes/pixel). Most hardware decoders output NV12 natively.
- **Zero-copy fast path**: When OBS requests NV12 (its preferred format), the driver performs a straight `memcpy` — no CPU-intensive color conversion needed.
- **Persistent frame buffer**: The last received frame is retained until explicitly cleared, preventing flickering when producer/consumer frame rates drift.
- **Static CRT linking** (`/MT`): The `.ax` file runs independently without requiring Visual C++ Redistributable packages.

## License

This project is licensed under the **MIT License** — see the [LICENSE](LICENSE) file for details.

Copyright © 2026 nekover0
