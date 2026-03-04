#include <windows.h>
#include <iostream>
#include <vector>
#include <thread>
#include <chrono>
#include <libyuv.h>

const int WIDTH = 1280;
const int HEIGHT = 720;
const int BPP = 4;
const size_t ARGB_FRAME_SIZE = WIDTH * HEIGHT * BPP;
const size_t NV12_FRAME_SIZE = WIDTH * HEIGHT * 3 / 2;

void GenerateTestFrame(std::vector<uint8_t>& buffer, int frameIndex) {
    // Fill background with a slowly color-cycling blue
    uint8_t bgBlue = 100 + (frameIndex % 155);
    for (size_t i = 0; i < buffer.size(); i += 4) {
        buffer[i] = bgBlue;  // B
        buffer[i+1] = 50;    // G
        buffer[i+2] = 50;    // R
        buffer[i+3] = 255;   // A
    }

    // Draw a moving red rectangle
    int squareSize = 200;
    int speed = 8;
    int xPos = (frameIndex * speed) % (WIDTH - squareSize);
    int yPos = (frameIndex * speed / 2) % (HEIGHT - squareSize);

    for (int y = yPos; y < yPos + squareSize; y++) {
        for (int x = xPos; x < xPos + squareSize; x++) {
            int index = (y * WIDTH + x) * BPP;
            buffer[index] = 0;       // B
            buffer[index + 1] = 0;   // G
            buffer[index + 2] = 255; // R
            buffer[index + 3] = 255; // A
        }
    }
}

int main() {
    std::cout << "Starting Mock Producer..." << std::endl;

    LPCWSTR pipeName = L"\\\\.\\pipe\\NekoCamPipe";
    
    std::cout << "Creating named pipe server: NekoCamPipe..." << std::endl;
    
    HANDLE hPipe = CreateNamedPipeW(
        pipeName,
        PIPE_ACCESS_OUTBOUND,
        PIPE_TYPE_BYTE | PIPE_WAIT,
        1,
        NV12_FRAME_SIZE,
        NV12_FRAME_SIZE,
        0,
        NULL
    );

    if (hPipe == INVALID_HANDLE_VALUE) {
        std::cerr << "Failed to create named pipe. Error: " << GetLastError() << std::endl;
        return 1;
    }

    std::cout << "Waiting for client connection (open OBS)..." << std::endl;
    BOOL connected = ConnectNamedPipe(hPipe, NULL) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);

    if (!connected) {
        std::cerr << "Failed to connect to client. Error: " << GetLastError() << std::endl;
        CloseHandle(hPipe);
        return 1;
    }

    std::cout << "Client connected successfully!" << std::endl;

    std::vector<uint8_t> argbBuffer(ARGB_FRAME_SIZE);
    std::vector<uint8_t> nv12Buffer(NV12_FRAME_SIZE);
    int frameIndex = 0;

    std::cout << "Transmitting 1280x720 NV12 frames at ~30 FPS..." << std::endl;

    while (true) {
        GenerateTestFrame(argbBuffer, frameIndex++);

        // Convert the test pattern to NV12 to simulate a real hardware decoder
        libyuv::ARGBToNV12(argbBuffer.data(), WIDTH * 4,
                           nv12Buffer.data(), WIDTH,
                           nv12Buffer.data() + (WIDTH * HEIGHT), WIDTH,
                           WIDTH, HEIGHT);

        DWORD bytesWritten = 0;
        BOOL success = WriteFile(
            hPipe,
            nv12Buffer.data(),
            nv12Buffer.size(),
            &bytesWritten,
            NULL
        );

        if (!success) {
            std::cerr << "Failed to write to pipe. Error: " << GetLastError() << ". Disconnecting." << std::endl;
            break;
        }

        if (frameIndex % 30 == 0) {
            std::cout << "Sent " << frameIndex << " frames..." << std::endl;
        }

        // Delay ~33ms for ~30 FPS
        Sleep(33);
    }

    CloseHandle(hPipe);
    return 0;
}
