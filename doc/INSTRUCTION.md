# Instruction: Publishing frames from an application to the NekoCam Driver

This document describes, based on the current repository code, how an external application can publish video frames into the NekoCam virtual camera driver using Windows named shared memory.

## 1. Data flow overview

```text
Producer App
  -> convert frames to NV12 in a supported mode
  -> write to shared memory Local\NekoCam.FrameBuffer
  -> update header fields: sequence, publishedSlot, timestamps
  -> SetEvent(Local\NekoCam.FrameReady)
Driver (SharedMemoryReceiver)
  -> wait on event or timeout (100 ms)
  -> validate header and sequence
  -> memcpy the published slot into FrameBuffer
  -> NekoCamPin exposes NV12 / I420 / YUY2 to consumer apps
```

Refer to `src/SharedMemoryReceiver.cpp` for the driver-side logic and `tests/mock_producer.cpp` for a reference producer implementation.

## 2. IPC contract (what the producer must follow)

All protocol constants are defined in `include/SharedMemoryProtocol.h`:

| Item | Current value |
|------|---------------|
| Mapping name | `Local\\NekoCam.FrameBuffer` |
| Event name | `Local\\NekoCam.FrameReady` |
| Version | `2` |
| Pixel format | `NV12` (`kPixelFormatNv12 = 1`) |
| Supported modes | `1280x720@30`, `1920x1080@30`, `1280x720@60` |
| Slot count | `3` |
| Frame size | `width * height * 3 / 2` bytes for the active mode |
| Mapping size | `GetMappingSize()` (header + 3 max-sized slots) |

Important notes:

- The driver accepts only the exact layout for a supported mode (magic, version, width, height, slotCount, slotSize, pixelFormat). Producer must use the same layout.
- The mapping and event live in the `Local\\` namespace, so producer and driver must run in the same Windows session.
- The protocol assumes a single producer; there is no arbitration for multiple concurrent producers.

## 3. Shared memory layout

The mapping contains a `SharedFrameBufferHeader` followed by `slotCount` contiguous NV12 frames:

```text
+-------------------------------+
| SharedFrameBufferHeader       |
+-------------------------------+
| Slot 0 - NV12 frame           |
+-------------------------------+
| Slot 1 - NV12 frame           |
+-------------------------------+
| Slot 2 - NV12 frame           |
+-------------------------------+
```

Header fields of interest:

| Field | Purpose | Should producer update? |
|-------|---------|-------------------------|
| `magic`, `version`, `width`, `height`, `slotCount`, `slotSize`, `pixelFormat` | Define and validate layout | Yes (InitializeLayout when creating mapping) |
| `publishedSlot` | Index of the slot that was last committed | Yes |
| `sequence` | Lock-free write marker: odd = write-in-progress, even = write-complete | Yes |
| `timestamp100ns` | Frame timestamp (100 ns units) | Recommended |
| `producerHeartbeat100ns` | Producer liveness heartbeat | Recommended |

The driver requires `sequence`, `publishedSlot` and a valid payload to accept a frame. Timestamps/heartbeat are optional for delivery correctness but useful for diagnostics.

## 4. Frame format requirements

The driver expects NV12 frames in one of the supported modes.

NV12 layout (contiguous):

```text
[Y plane: width × height bytes]
[UV plane: width × height/2 bytes (interleaved U,V)]
Total = width × height × 3 / 2 bytes
```

Practical requirements:

- No padding between Y and UV planes: the UV plane follows immediately after the Y plane.
- Stride: Y stride = 1280, UV stride = 1280 (interleaved pairs per row).
- If your source has different stride or layout, repack into a contiguous NV12 buffer before publishing.
- If your source is not NV12, convert it (the repo uses libyuv in `tests/mock_producer.cpp`).

## 5. Producer initialization sequence

The mapping/event may be created by the producer or by the driver — both sides call CreateFileMapping/CreateEvent so either order works.

Step 1 — open/create mapping and event:

```cpp
const size_t mappingSize = NekoCam::SharedMemory::GetMappingSize();

HANDLE mappingHandle = CreateFileMappingW(
    INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
    static_cast<DWORD>(mappingSize >> 32), static_cast<DWORD>(mappingSize & 0xffffffff),
    NekoCam::SharedMemory::kMappingName);

auto* header = static_cast<NekoCam::SharedMemory::SharedFrameBufferHeader*>(
    MapViewOfFile(mappingHandle, FILE_MAP_ALL_ACCESS, 0, 0, mappingSize));

HANDLE frameReadyEvent = CreateEventW(nullptr, FALSE, FALSE, NekoCam::SharedMemory::kFrameReadyEventName);
```

Note: `CreateEventW(..., FALSE, FALSE, ...)` creates an auto-reset event (matching the driver's expectation).

Step 2 — initialize layout if mapping is new, layout is invalid, or the producer is switching mode:

```cpp
if (!NekoCam::SharedMemory::HasExpectedLayout(*header)) {
    std::memset(header, 0, mappingSize);
  NekoCam::SharedMemory::InitializeLayout(*header, width, height);
}
```

Recommendation: if you implement the producer in C/C++, include `SharedMemoryProtocol.h` to avoid layout mismatch; when implementing in other languages, ensure the header struct and field order/size match exactly.

## 6. Committing a single frame (correct write sequence)

This is the most important part. The producer MUST follow the atomic sequence handshake to avoid the driver reading a partially-written frame.

Step 0 — prepare a valid NV12 frame (see Section 4). Example conversion using libyuv (used in the repo):

```cpp
libyuv::ARGBToNV12(
    argbBuffer.data(), WIDTH * 4,
    nv12Buffer.data(), WIDTH,
    nv12Buffer.data() + (WIDTH * HEIGHT), WIDTH,
    WIDTH, HEIGHT);
```

If your pipeline already provides NV12, skip conversion.

Steps 1–6 — write and commit the frame atomically:

```cpp
uint64_t sequence = NekoCam::SharedMemory::SequenceRef(*header).load(std::memory_order_acquire);
if (NekoCam::SharedMemory::IsWriteInProgress(sequence)) {
    ++sequence;
}

// Mark write-in-progress (odd)
NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 1, std::memory_order_release);

// Copy frame payload into the chosen slot
std::memcpy(NekoCam::SharedMemory::GetSlotData(*header, nextSlot), nv12Frame.data(), nv12Frame.size());

// Update metadata
const uint64_t now100ns = GetSystemTime100ns();
NekoCam::SharedMemory::TimestampRef(*header).store(now100ns, std::memory_order_release);
NekoCam::SharedMemory::ProducerHeartbeatRef(*header).store(now100ns, std::memory_order_release);
NekoCam::SharedMemory::PublishedSlotRef(*header).store(nextSlot, std::memory_order_release);

// Mark write-complete (even) and signal the consumer
NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 2, std::memory_order_release);
SetEvent(frameReadyEvent);

nextSlot = (nextSlot + 1) % header->slotCount;
```

Meaning of `sequence`:

- odd value = a producer is currently writing (consumer must skip)
- even value = last write completed (consumer may read)

The driver implements the symmetrical check in `SharedMemoryReceiver::ReceiveLoop()`:

1. `WaitForSingleObject(frameReadyEvent, 100)`
2. load `startSequence`
3. skip if `startSequence == 0`, unchanged from last read, or odd
4. load `publishedSlot` and copy payload
5. load `endSequence`
6. if `endSequence != startSequence` or `endSequence` is odd -> discard and retry
7. else accept the frame and write it to `FrameBuffer`

Therefore the producer must write `sequence` odd before memcpy, set `publishedSlot` and other metadata, then write `sequence` even and finally `SetEvent()`.

## 7. Recommended publish loop

A minimal publish loop:

```text
while (running) {
  1. Acquire frame from decoder/source
  2. Convert/repack to contiguous NV12 in the active mode
  3. Mark sequence odd
  4. memcpy to current slot
  5. Update timestamp + heartbeat + publishedSlot
  6. Mark sequence even
  7. SetEvent(frameReadyEvent)
  8. Rotate to the next slot (circular)
}
```

`tests/mock_producer.cpp` sleeps based on the selected mode (`720p30`, `1080p30`, `720p60`). The protocol does not carry FPS explicitly; the producer must publish the same mode the consuming application negotiates with the driver.

## 8. Minimal reference code (producer helper)

A compact helper derived from `tests/mock_producer.cpp`:

```cpp
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <vector>
#include "SharedMemoryProtocol.h"

uint64_t GetSystemTime100ns() { /* same as repo */ }

bool PublishNv12Frame(header, frameReadyEvent, frameData, frameSize, nextSlot) {
  if (frameSize != NekoCam::SharedMemory::kFrameSize) return false;

  uint64_t sequence = NekoCam::SharedMemory::SequenceRef(*header).load(std::memory_order_acquire);
  if (NekoCam::SharedMemory::IsWriteInProgress(sequence)) ++sequence;

  NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 1, std::memory_order_release);
  std::memcpy(NekoCam::SharedMemory::GetSlotData(*header, nextSlot), frameData, frameSize);

  const uint64_t now100ns = GetSystemTime100ns();
  NekoCam::SharedMemory::TimestampRef(*header).store(now100ns, std::memory_order_release);
  NekoCam::SharedMemory::ProducerHeartbeatRef(*header).store(now100ns, std::memory_order_release);
  NekoCam::SharedMemory::PublishedSlotRef(*header).store(nextSlot, std::memory_order_release);
  NekoCam::SharedMemory::SequenceRef(*header).store(sequence + 2, std::memory_order_release);

  SetEvent(frameReadyEvent);
  nextSlot = (nextSlot + 1) % header->slotCount;
  return true;
}
```

If you implement the producer in another language the sequence of operations must be identical: open mapping/event, replicate the header layout exactly, write sequence odd -> memcpy -> metadata -> sequence even -> SetEvent.

## 9. How the driver consumes frames

After a correct commit by the producer:

- `SharedMemoryReceiver` copies the latest NV12 frame into `FrameBuffer`.
- `FrameBuffer` stores the last valid frame; if the producer stalls the driver will continue serving the last frame.
- `CVCamPin::FillBuffer()` reads `FrameBuffer` and:
  - memcpy directly for NV12 consumers
  - convert NV12->I420 for I420 consumers
  - convert NV12->YUY2 for YUY2 consumers
- If the producer publishes a different resolution than the negotiated media type, the driver treats that as a mode mismatch and falls back to the placeholder frame until the published mode matches.
- The pre-rendered "NekoCam: No Media Connected" frame is shown only before any valid frame has ever been published.

Implications:

- A frozen image often means the producer stopped publishing; the driver retains the last valid frame by design.
- If the placeholder appears, likely no valid frame has been published yet.

## 10. Integration checklist

Before debugging, verify:

1. The driver is registered (`regsvr32`) and appears as "NekoCam Virtual Camera".
2. Producer opens mapping `Local\\NekoCam.FrameBuffer`.
3. Producer opens event `Local\\NekoCam.FrameReady`.
4. Header was initialized with `InitializeLayout()` (correct version).
5. Frames are NV12 1280×720 contiguous, size `1,382,400` bytes.
6. `publishedSlot` is within `[0, 1, 2]`.
7. `sequence` toggles odd -> even per commit.
8. `SetEvent()` is called after commit.
9. Producer and consumer run in the same Windows session.

## 11. Common failures and diagnostics

"NekoCam: No Media Connected"

Common causes:

- No valid frame has ever been committed.
- `magic/version/width/height/slotCount/slotSize/pixelFormat` do not match the driver's expectations.
- `sequence` not set back to an even value after writing.
- `SetEvent()` not called after commit.

Color issues or corrupted frames

Check:

- You are writing NV12 (not ARGB/I420/BGRA).
- UV data is interleaved (U,V pairs), not separate planes.
- If your source has padding/stride differences, repack into contiguous NV12 before publishing.

Frozen frames

This is frequently expected because the driver keeps the last valid frame. If continuous updates are required, the producer must keep publishing frames and signaling the event.

Driver appears connected but no new frames

Check:

- Producer is rotating `nextSlot = (nextSlot + 1) % header->slotCount`.
- `publishedSlot` is updated before the final `sequence` write.
- There is not a second producer interfering with the layout.

## 12. Files to read for implementation details

- `include/SharedMemoryProtocol.h` — authoritative IPC contract.
- `src/SharedMemoryReceiver.cpp` — driver receive loop and validation.
- `src/NekoCamPin.cpp` — how frames are exposed to consumer apps.
- `tests/mock_producer.cpp` — a working reference producer implementation.

## 13. Conclusion

To publish frames into the driver an application needs to do four things correctly:

1. Open/create the named shared mapping and the auto-reset event with the exact names.
2. Produce contiguous NV12 frames at 1280×720.
3. Write a slot using the handshake: `sequence` odd -> payload -> metadata -> `sequence` even.
4. Call `SetEvent(Local\\NekoCam.FrameReady)` after the commit.

For a working example start by copying `tests/mock_producer.cpp`, replace the test-frame generator with your real frames, and keep the header/sequence contract defined in `SharedMemoryProtocol.h` unchanged.
