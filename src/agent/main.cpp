#include "transport.h"
#include "windows_graphics_capture.h"

#include <windows.h>
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

namespace
{
    using Microsoft::WRL::ComPtr;

    constexpr std::array<std::byte, 12> kAgentHello{
        std::byte{'M'}, std::byte{'O'}, std::byte{'S'}, std::byte{'A'},
        std::byte{'I'}, std::byte{'C'}, std::byte{'-'}, std::byte{'A'},
        std::byte{'G'}, std::byte{'E'}, std::byte{'N'}, std::byte{'T'}
    };
    constexpr std::array<std::byte, 11> kHostWelcome{
        std::byte{'M'}, std::byte{'O'}, std::byte{'S'}, std::byte{'A'},
        std::byte{'I'}, std::byte{'C'}, std::byte{'-'}, std::byte{'H'},
        std::byte{'O'}, std::byte{'S'}, std::byte{'T'}
    };

    struct MonitorSelection
    {
        HMONITOR primary = nullptr;
        HMONITOR first = nullptr;
    };

    BOOL CALLBACK FindPrimaryMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data)
    {
        auto* selection = reinterpret_cast<MonitorSelection*>(data);
        if (selection->first == nullptr) selection->first = monitor;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info) && (info.dwFlags & MONITORINFOF_PRIMARY) != 0)
            selection->primary = monitor;
        return TRUE;
    }

    HMONITOR GetDefaultMonitor()
    {
        MonitorSelection selection{};
        EnumDisplayMonitors(nullptr, nullptr, FindPrimaryMonitor,
            reinterpret_cast<LPARAM>(&selection));
        return selection.primary != nullptr ? selection.primary : selection.first;
    }

    void PrintUsage()
    {
        std::cout << "Mosaic Agent - display streaming prototype\n"
                  << "Usage: mosaic-agent <host-address> [port]\n"
                  << "Example: mosaic-agent 192.168.1.20 47832\n";
    }

    bool EncodeJpeg(IWICImagingFactory* factory, UINT width, UINT height,
        const std::vector<BYTE>& bgra, std::vector<std::byte>& jpeg, std::string& error)
    {
        if (factory == nullptr || width == 0 || height == 0
            || bgra.size() != static_cast<std::size_t>(width) * height * 4)
        {
            error = "Invalid image supplied to the MJPEG encoder.";
            return false;
        }

        ComPtr<IWICBitmap> bitmap;
        HRESULT hr = factory->CreateBitmapFromMemory(width, height,
            GUID_WICPixelFormat32bppBGRA, width * 4,
            static_cast<UINT>(bgra.size()), const_cast<BYTE*>(bgra.data()),
            bitmap.GetAddressOf());
        if (FAILED(hr)) { error = "WIC could not create a bitmap from the captured frame."; return false; }

        ComPtr<IWICFormatConverter> converter;
        hr = factory->CreateFormatConverter(converter.GetAddressOf());
        if (FAILED(hr)) { error = "WIC could not create a JPEG pixel-format converter."; return false; }
        hr = converter->Initialize(bitmap.Get(), GUID_WICPixelFormat24bppBGR,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (FAILED(hr)) { error = "WIC could not convert the captured frame to JPEG colour format."; return false; }

        ComPtr<IStream> memoryStream;
        hr = CreateStreamOnHGlobal(nullptr, TRUE, memoryStream.GetAddressOf());
        if (FAILED(hr)) { error = "Could not allocate an in-memory JPEG stream."; return false; }

        ComPtr<IWICStream> wicStream;
        hr = factory->CreateStream(wicStream.GetAddressOf());
        if (FAILED(hr)) { error = "WIC could not create an output stream."; return false; }
        hr = wicStream->InitializeFromIStream(memoryStream.Get());
        if (FAILED(hr)) { error = "WIC could not initialise the output stream."; return false; }

        ComPtr<IWICBitmapEncoder> encoder;
        hr = factory->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, encoder.GetAddressOf());
        if (FAILED(hr)) { error = "WIC JPEG encoding is unavailable."; return false; }
        hr = encoder->Initialize(wicStream.Get(), WICBitmapEncoderNoCache);
        if (FAILED(hr)) { error = "WIC could not initialise the JPEG encoder."; return false; }

        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> properties;
        hr = encoder->CreateNewFrame(frame.GetAddressOf(), properties.GetAddressOf());
        if (FAILED(hr)) { error = "WIC could not create a JPEG frame."; return false; }

        PROPBAG2 option{};
        option.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT quality;
        VariantInit(&quality);
        quality.vt = VT_R4;
        quality.fltVal = 0.72f;
        if (properties) properties->Write(1, &option, &quality);
        VariantClear(&quality);

        hr = frame->Initialize(properties.Get());
        if (FAILED(hr)) { error = "WIC could not initialise the JPEG frame."; return false; }
        hr = frame->SetSize(width, height);
        if (FAILED(hr)) { error = "WIC rejected the captured frame dimensions."; return false; }
        WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
        hr = frame->SetPixelFormat(&pixelFormat);
        if (FAILED(hr) || pixelFormat != GUID_WICPixelFormat24bppBGR)
        {
            error = "WIC JPEG encoder does not support the required pixel format.";
            return false;
        }
        hr = frame->WriteSource(converter.Get(), nullptr);
        if (FAILED(hr)) { error = "WIC failed to encode the captured frame."; return false; }
        hr = frame->Commit();
        if (FAILED(hr)) { error = "WIC could not finalise the JPEG frame."; return false; }
        hr = encoder->Commit();
        if (FAILED(hr)) { error = "WIC could not finalise the JPEG image."; return false; }

        STATSTG stat{};
        hr = memoryStream->Stat(&stat, STATFLAG_NONAME);
        if (FAILED(hr) || stat.cbSize.QuadPart == 0
            || stat.cbSize.QuadPart > mosaic::protocol::kMaximumPayloadSize
                - mosaic::protocol::kVideoFramePrefixSize)
        {
            error = "Encoded JPEG size is invalid or exceeds the Mosaic packet limit.";
            return false;
        }
        LARGE_INTEGER beginning{};
        hr = memoryStream->Seek(beginning, STREAM_SEEK_SET, nullptr);
        if (FAILED(hr)) { error = "Could not rewind the encoded JPEG stream."; return false; }
        jpeg.resize(static_cast<std::size_t>(stat.cbSize.QuadPart));
        ULONG bytesRead = 0;
        hr = memoryStream->Read(jpeg.data(), static_cast<ULONG>(jpeg.size()), &bytesRead);
        if (FAILED(hr) || bytesRead != jpeg.size())
        {
            error = "Could not read the complete encoded JPEG frame.";
            jpeg.clear();
            return false;
        }
        return true;
    }

    bool ApplyRemoteInput(std::span<const std::byte> payload, std::string& error)
    {
        mosaic::protocol::InputEvent event{};
        if (!mosaic::protocol::DecodeInputEvent(payload, event))
        {
            error = "Host sent a malformed remote-input event.";
            return false;
        }
        INPUT input{};
        input.type = INPUT_MOUSE;
        switch (event.kind)
        {
        case mosaic::protocol::InputKind::MouseMove:
        {
            const int width = GetSystemMetrics(SM_CXSCREEN);
            const int height = GetSystemMetrics(SM_CYSCREEN);
            if (width <= 0 || height <= 0) return false;
            const int x = static_cast<int>((static_cast<std::uint64_t>(event.x) * (width - 1) + 32767) / 65535);
            const int y = static_cast<int>((static_cast<std::uint64_t>(event.y) * (height - 1) + 32767) / 65535);
            SetCursorPos(x, y);
            return true;
        }
        case mosaic::protocol::InputKind::MouseButton:
            switch (event.code)
            {
            case 1: input.mi.dwFlags = event.action == mosaic::protocol::InputAction::Down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
            case 2: input.mi.dwFlags = event.action == mosaic::protocol::InputAction::Down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
            case 3: input.mi.dwFlags = event.action == mosaic::protocol::InputAction::Down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
            default: return false;
            }
            break;
        case mosaic::protocol::InputKind::MouseWheel:
            input.mi.dwFlags = MOUSEEVENTF_WHEEL;
            input.mi.mouseData = static_cast<DWORD>(event.value);
            break;
        case mosaic::protocol::InputKind::Key:
            input.type = INPUT_KEYBOARD;
            input.ki.wVk = event.code;
            input.ki.dwFlags = event.action == mosaic::protocol::InputAction::Up ? KEYEVENTF_KEYUP : 0;
            break;
        default: return false;
        }
        if (SendInput(1, &input, sizeof(INPUT)) != 1)
        {
            error = "Windows rejected a remote-input event (SendInput failed).";
            return false;
        }
        return true;
    }

    bool CaptureAndEncode(WindowsGraphicsCapture& capture, ID3D11Device* device,
        ID3D11DeviceContext* context, IWICImagingFactory* factory,
        ComPtr<ID3D11Texture2D>& staging, std::vector<BYTE>& pixels,
        std::vector<std::byte>& jpeg, UINT& width, UINT& height, std::string& error)
    {
        width = capture.FrameWidth();
        height = capture.FrameHeight();
        if (width == 0 || height == 0) return false;

        D3D11_TEXTURE2D_DESC readback{};
        readback.Width = width;
        readback.Height = height;
        readback.MipLevels = 1;
        readback.ArraySize = 1;
        readback.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        readback.SampleDesc.Count = 1;
        readback.Usage = D3D11_USAGE_STAGING;
        readback.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

        D3D11_TEXTURE2D_DESC current{};
        if (staging) staging->GetDesc(&current);
        if (!staging || current.Width != width || current.Height != height
            || current.Format != readback.Format)
        {
            staging.Reset();
            const HRESULT createResult = device->CreateTexture2D(&readback, nullptr,
                staging.GetAddressOf());
            if (FAILED(createResult))
            {
                error = "Could not allocate the GPU readback texture.";
                return false;
            }
        }

        if (!capture.CopyLatestFrameTo(staging.Get())) return false;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT mapResult = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(mapResult)) { error = "Could not read back the captured GPU frame."; return false; }

        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
        pixels.resize(rowBytes * height);
        for (UINT row = 0; row < height; ++row)
            std::memcpy(pixels.data() + static_cast<std::size_t>(row) * rowBytes,
                static_cast<const BYTE*>(mapped.pData) + static_cast<std::size_t>(row) * mapped.RowPitch,
                rowBytes);
        context->Unmap(staging.Get(), 0);
        return EncodeJpeg(factory, width, height, pixels, jpeg, error);
    }
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 3) { PrintUsage(); return 2; }
    const std::string host = argv[1];
    unsigned long parsedPort = 47832;
    if (argc == 3)
    {
        char* end = nullptr;
        parsedPort = std::strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || parsedPort == 0 || parsedPort > 65535)
        { PrintUsage(); return 2; }
    }

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(comResult)) { std::cerr << "Could not initialise COM for WIC.\n"; return 1; }
    ComPtr<IWICImagingFactory> wicFactory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(wicFactory.GetAddressOf()));
    if (FAILED(hr)) { std::cerr << "Could not initialise Windows Imaging Component.\n"; CoUninitialize(); return 1; }

    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<ID3D11DeviceContext> d3dContext;
    constexpr D3D_FEATURE_LEVEL featureLevels[]{ D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL createdFeatureLevel{};
    const HRESULT deviceResult = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE,
        nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, featureLevels,
        static_cast<UINT>(std::size(featureLevels)), D3D11_SDK_VERSION,
        d3dDevice.GetAddressOf(), &createdFeatureLevel, d3dContext.GetAddressOf());
    if (FAILED(deviceResult))
    {
        std::cerr << "Could not initialise the Agent Direct3D device. HRESULT: "
                  << std::hex << static_cast<unsigned long>(deviceResult) << '\n';
        CoUninitialize(); return 1;
    }

    const HMONITOR monitor = GetDefaultMonitor();
    if (monitor == nullptr) { std::cerr << "Windows did not report an available display.\n"; CoUninitialize(); return 1; }

    WindowsGraphicsCapture capture;
    std::wstring captureError;
    if (!capture.Start(nullptr, monitor, d3dDevice.Get(), d3dContext.Get(), captureError, true))
    {
        std::wcerr << L"Display capture could not start: " << captureError << L'\n';
        CoUninitialize(); return 1;
    }

    mosaic::transport::TcpConnection connection;
    std::string error;
    if (!connection.Connect(host, static_cast<std::uint16_t>(parsedPort), error))
    {
        std::cerr << "Connection failed: " << error << '\n';
        capture.Stop(); CoUninitialize(); return 1;
    }

    mosaic::protocol::PacketHeader hello{
        mosaic::protocol::MessageType::Hello, static_cast<std::uint32_t>(kAgentHello.size()), 1, 0
    };
    if (!connection.SendPacket(hello, kAgentHello, error))
    {
        std::cerr << "Handshake send failed: " << error << '\n';
        capture.Stop(); CoUninitialize(); return 1;
    }

    mosaic::protocol::PacketHeader response{};
    std::vector<std::byte> payload;
    if (!connection.ReceivePacket(response, payload, error)
        || response.type != mosaic::protocol::MessageType::Welcome
        || payload.size() != kHostWelcome.size()
        || !std::equal(payload.begin(), payload.end(), kHostWelcome.begin()))
    {
        std::cerr << "Host handshake rejected: " << error << '\n';
        capture.Stop(); CoUninitialize(); return 1;
    }

    std::cout << "Connected to Mosaic Host at " << host << ':' << parsedPort
              << ". Streaming primary display as MJPEG (10 FPS target). Press Ctrl+C to stop.\n";

    ComPtr<ID3D11Texture2D> staging;
    std::vector<BYTE> pixels;
    std::vector<std::byte> jpeg;
    std::vector<std::byte> framePayload;
    std::uint64_t sequence = 2;
    std::uint64_t lastCapturedFrame = 0;
    std::uint64_t sentFrames = 0;
    std::uint64_t lastReportedFrames = 0;
    auto nextFrame = std::chrono::steady_clock::now();
    auto nextHeartbeat = nextFrame + std::chrono::seconds(2);
    auto lastReport = nextFrame;

    while (connection.IsOpen())
    {
        // Host-to-Agent input is full-duplex with the video stream. Poll it
        // between capture iterations so mouse motion remains responsive.
        while (connection.WaitReadable(0))
        {
            mosaic::protocol::PacketHeader incomingHeader{};
            std::vector<std::byte> incomingPayload;
            if (!connection.ReceivePacket(incomingHeader, incomingPayload, error)) break;
            if (incomingHeader.type == mosaic::protocol::MessageType::InputEvent)
            {
                if (!ApplyRemoteInput(incomingPayload, error)) break;
            }
            else if (incomingHeader.type != mosaic::protocol::MessageType::Pong)
            {
                error = "Host sent an unexpected message type.";
                break;
            }
        }
        if (!error.empty()) break;
        auto now = std::chrono::steady_clock::now();
        if (now >= nextFrame)
        {
            const auto capturedFrames = capture.FramesReceived();
            if (capturedFrames != 0 && capturedFrames != lastCapturedFrame)
            {
                UINT width = 0, height = 0;
                if (CaptureAndEncode(capture, d3dDevice.Get(), d3dContext.Get(),
                    wicFactory.Get(), staging, pixels, jpeg, width, height, error))
                {
                    mosaic::protocol::VideoFrameDescriptor descriptor{
                        mosaic::protocol::VideoCodec::Mjpeg, 0, width, height
                    };
                    mosaic::protocol::EncodedVideoFramePrefix prefix{};
                    if (!mosaic::protocol::EncodeVideoFramePrefix(descriptor, prefix))
                    {
                        error = "Could not encode the VideoFrame metadata.";
                        break;
                    }
                    framePayload.resize(prefix.size() + jpeg.size());
                    std::copy(prefix.begin(), prefix.end(), framePayload.begin());
                    std::copy(jpeg.begin(), jpeg.end(), framePayload.begin() + prefix.size());
                    const auto timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count() / 100;
                    mosaic::protocol::PacketHeader packet{
                        mosaic::protocol::MessageType::VideoFrame,
                        static_cast<std::uint32_t>(framePayload.size()), sequence++,
                        static_cast<std::uint64_t>(timestamp)
                    };
                    if (!connection.SendPacket(packet, framePayload, error))
                    {
                        std::cerr << "Video transmission failed: " << error << '\n';
                        break;
                    }
                    ++sentFrames;
                    lastCapturedFrame = capturedFrames;
                }
                else if (!error.empty())
                {
                    std::cerr << "Frame encoding failed: " << error << '\n';
                    break;
                }
            }
            nextFrame = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        }

        now = std::chrono::steady_clock::now();
        if (now >= nextHeartbeat)
        {
            mosaic::protocol::PacketHeader ping{
                mosaic::protocol::MessageType::Ping, 0, sequence++, 0
            };
            if (!connection.SendPacket(ping, {}, error))
            {
                std::cerr << "Host connection lost: " << error << '\n';
                break;
            }
            bool receivedPong = false;
            const auto pongDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!receivedPong && std::chrono::steady_clock::now() < pongDeadline)
            {
                if (!connection.WaitReadable(100)) continue;
                mosaic::protocol::PacketHeader incomingHeader{};
                std::vector<std::byte> incomingPayload;
                if (!connection.ReceivePacket(incomingHeader, incomingPayload, error)) break;
                if (incomingHeader.type == mosaic::protocol::MessageType::Pong)
                    receivedPong = true;
                else if (incomingHeader.type == mosaic::protocol::MessageType::InputEvent)
                {
                    if (!ApplyRemoteInput(incomingPayload, error)) break;
                }
                else { error = "Host sent an unexpected message during heartbeat."; break; }
            }
            if (!receivedPong)
            {
                if (error.empty()) error = "Timed out waiting for Host heartbeat response.";
                std::cerr << "Host heartbeat failed: " << error << '\n';
                break;
            }
            nextHeartbeat = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }

        if (now - lastReport >= std::chrono::seconds(2))
        {
            const auto frames = capture.FramesReceived();
            std::cout << "Capture " << capture.FrameWidth() << 'x' << capture.FrameHeight()
                      << ", sent " << (sentFrames - lastReportedFrames) / 2
                      << " JPEG frames/s (approx.), " << sentFrames << " total.\n";
            lastReportedFrames = sentFrames;
            lastReport = now;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    if (!error.empty()) std::cerr << "Mosaic Agent stopped: " << error << '\n';
    mosaic::protocol::PacketHeader goodbye{
        mosaic::protocol::MessageType::Goodbye, 0, sequence, 0
    };
    connection.SendPacket(goodbye, {}, error);
    capture.Stop();
    CoUninitialize();
    return 0;
}
