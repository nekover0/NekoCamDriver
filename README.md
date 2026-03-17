# NekoCam Virtual Camera Driver

A lightweight DirectShow virtual camera driver for Windows that receives video frames over shared memory and exposes them as a standard webcam device to any application (OBS Studio, Discord, Google Meet, Zoom, etc.).

> **Use Case:** Turn your phone into a wireless webcam — stream camera frames from an Android/iOS companion app to this driver over LAN or USB, and it appears as a native camera on your PC.

## Architecture

```
┌──────────────┐    Network/USB     ┌──────────────────┐  Shared Memory  ┌─────────────────────┐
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
2. **Desktop App → Driver**: Decoded **NV12** frames (12 bpp, ~62.5% smaller than ARGB) published into shared memory `Local\\NekoCam.FrameBuffer`.
3. **Driver → Consumer Apps**: The driver negotiates the best format with the requesting application:
   - **NV12** → Zero-copy `memcpy` (fastest path, preferred by most modern apps)
   - **I420** → Direct `libyuv::NV12ToI420` conversion
   - **YUY2** → Two-step `NV12 → I420 → YUY2` via libyuv

**Supported modes:** `1280x720@30`, `1920x1080@30`, `1280x720@60`

### Frame Pipeline

Frames travel through five stages inside the driver from the moment the producer writes to shared memory to the moment the consumer application receives the sample:

1. **Producer → Shared Memory** — The producer writes a raw NV12 frame into one of three ring-buffer slots in `Local\NekoCam.FrameBuffer`. It uses a sequence-number handshake (odd = write-in-progress, even = write-complete) to guard against torn reads, then fires the auto-reset event `Local\NekoCam.FrameReady`.

2. **SharedMemoryReceiver** — A background driver thread waits on the event (100 ms timeout). It validates the header layout, then performs a double-checked sequence load: reads `startSequence`, copies the payload, reads `endSequence`; if they differ or are odd the frame is discarded and the loop retries. On success it calls `FrameBuffer::WriteFrame()`.

3. **FrameBuffer** — A mutex-protected buffer holds the latest committed NV12 frame and its metadata (timestamp, sequence, frame duration). If the producer stalls the last valid frame is kept; after ~10 seconds of no heartbeat the cache is cleared and the placeholder is shown instead.

4. **NekoCamPin::FillBuffer()** — For every frame the consumer requests, the pin reads from `FrameBuffer` and either delivers the raw NV12 bytes directly (zero-copy fast path) or converts on the fly:
   - **I420** → `libyuv::NV12ToI420` (de-interleave UV planes)
   - **YUY2** → two-step `NV12 → I420 → YUY2` via libyuv
   
   If no valid frame is available it renders a "NekoCam: No Media Connected" placeholder in the requested format.

5. **Consumer Application** — The DirectShow sample is timestamped (aligned to the producer's clock when available, otherwise derived from frame count × frame duration) and delivered at the negotiated rate to OBS Studio, Discord, Zoom, etc.

```
Producer  ──(shared memory write + SetEvent)──>  SharedMemoryReceiver (thread)
              [sequence handshake + validation]
                         │
                         ▼
                    FrameBuffer  (mutex-guarded NV12 cache)
                         │
                         ▼
              NekoCamPin::FillBuffer()  (format conversion if needed)
                         │
              ┌──────────┼──────────┐
              NV12      I420       YUY2
          (zero-copy) (libyuv)  (libyuv)
              └──────────┼──────────┘
                         ▼
               Consumer App (OBS / Discord / Zoom …)
```

## Project Structure

```
NekoCamDriver/
├── CMakeLists.txt              # Root build config (C++20, static CRT, FetchContent)
├── include/
│   ├── Filters.h               # COM GUIDs for the DirectShow filter
│   ├── FormatConverter.h        # Color space conversion API (ARGB↔NV12↔I420↔YUY2)
│   ├── FrameBuffer.h           # Thread-safe last-valid-frame cache
│   ├── SharedMemoryProtocol.h  # Shared-memory layout and synchronization contract
│   ├── SharedMemoryReceiver.h  # Shared-memory reader (latest committed NV12)
│   ├── NekoCamFilter.h         # DirectShow CSource filter
│   └── NekoCamPin.h            # DirectShow CSourceStream pin
├── src/
│   ├── CMakeLists.txt          # Driver library build target (.ax)
│   ├── dllmain.cpp             # COM exports & DllRegisterServer
│   ├── FormatConverter.cpp     # libyuv wrapper implementations
│   ├── FrameBuffer.cpp         # Mutex-guarded last-valid-frame storage
│   ├── SharedMemoryReceiver.cpp # Shared-memory read loop with latest-frame semantics
│   ├── NekoCamFilter.cpp       # Filter initialization & shared-memory ownership
│   ├── NekoCamPin.cpp          # FillBuffer, media type negotiation, "No Media" screen
│   └── NekoCamDriver.def       # DLL export definitions
├── tests/
│   ├── CMakeLists.txt          # Test targets (GTest + MockProducer)
│   ├── test_main.cpp           # Unit tests for FrameBuffer & FormatConverter
│   └── mock_producer.cpp       # Simulated frame producer (publishes NV12 over shared memory)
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
3. Run the mock producer in the mode you want to test:

```powershell
.\build\tests\Debug\NekoCamMockProducer.exe 720p30
.\build\tests\Debug\NekoCamMockProducer.exe 1080p30
.\build\tests\Debug\NekoCamMockProducer.exe 720p60
```

You should see a moving red rectangle on a cycling blue background in OBS.

The producer does not auto-switch based on the media type chosen by the consumer app. Start the producer in the same mode you expect the app to negotiate.

### Integration with Your Own Producer

Publish raw **NV12** frames in one of the supported modes (`1280x720@30`, `1920x1080@30`, `1280x720@60`) to the shared-memory mapping:

```
Local\NekoCam.FrameBuffer
```

Signal the auto-reset event after each committed frame:

```
Local\NekoCam.FrameReady
```

**NV12 Layout** (for a single frame):
```
[Y plane: width × height bytes] [UV plane: width × height/2 bytes (interleaved U,V)]
```

The driver keeps the last valid frame when the producer stalls or disconnects, and only displays the "**NekoCam: No Media Connected**" placeholder before any valid frame has ever been published.

## Testing

```powershell
# Run all unit tests
cmake --build build --config Debug
.\build\tests\Debug\NekoCamTests.exe
```

**Test Coverage:**
| Suite | Tests | What it verifies |
|-------|-------|------------------|
| `FrameBufferTest` | 5 | Initialization, persistent frame retention, invalid-write protection, dynamic layout handling |
| `SharedMemoryProtocolTest` | 2 | Dynamic layout validation for supported modes |
| `FormatConverterTest` | 3 | ARGB→I420, ARGB→NV12, ARGB→YUY2 color accuracy (BT.601 tolerances) |

Memory leak detection is enabled automatically via MSVC CRT debug heap (`_CrtSetDbgFlag`).

## Output Formats

| Format | Bits/Pixel | Layout | Best For |
|--------|-----------|--------|----------|
| **NV12** | 12 | Y plane + interleaved UV | Modern apps (Media Foundation, OBS) |
| **I420** | 12 | Y + U + V separate planes | Cross-platform compatibility |
| **YUY2** | 16 | Interleaved YUYV | Legacy DirectShow applications |

## Key Design Decisions

- **NV12 as IPC format**: Reduces shared-memory bandwidth by **62.5%** compared to ARGB (1.5 vs 4 bytes/pixel). Most hardware decoders output NV12 natively.
- **Zero-copy fast path**: When OBS requests NV12 (its preferred format), the driver performs a straight `memcpy` — no CPU-intensive color conversion needed.
- **Latest committed frame semantics**: The driver only replaces its cache with fully committed frames and keeps the previous valid frame if the producer stalls.
- **Static CRT linking** (`/MT`): The `.ax` file runs independently without requiring Visual C++ Redistributable packages.

## License

This project is licensed under the **MIT License** — see the [LICENSE](LICENSE) file for details.

Copyright © 2026 nekover0
