#include "transport.h"
#include "windows_graphics_capture.h"

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace
{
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
        if (selection->first == nullptr)
            selection->first = monitor;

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
        std::cout << "Mosaic Agent - display capture prototype\n"
                  << "Usage: mosaic-agent <host-address> [port]\n"
                  << "Example: mosaic-agent 192.168.1.20 47832\n";
    }
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 3)
    {
        PrintUsage();
        return 2;
    }

    const std::string host = argv[1];
    unsigned long parsedPort = 47832;
    if (argc == 3)
    {
        char* end = nullptr;
        parsedPort = std::strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || parsedPort == 0 || parsedPort > 65535)
        {
            PrintUsage();
            return 2;
        }
    }

    Microsoft::WRL::ComPtr<ID3D11Device> d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3dContext;
    constexpr D3D_FEATURE_LEVEL featureLevels[]{ D3D_FEATURE_LEVEL_11_0 };
    D3D_FEATURE_LEVEL createdFeatureLevel{};
    const HRESULT deviceResult = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        featureLevels,
        static_cast<UINT>(std::size(featureLevels)),
        D3D11_SDK_VERSION,
        d3dDevice.GetAddressOf(),
        &createdFeatureLevel,
        d3dContext.GetAddressOf());
    if (FAILED(deviceResult))
    {
        std::cerr << "Could not initialise the Agent Direct3D device. HRESULT: "
                  << std::hex << static_cast<unsigned long>(deviceResult) << '\n';
        return 1;
    }

    const HMONITOR monitor = GetDefaultMonitor();
    if (monitor == nullptr)
    {
        std::cerr << "Windows did not report an available display.\n";
        return 1;
    }

    WindowsGraphicsCapture capture;
    std::wstring captureError;
    if (!capture.Start(nullptr, monitor, d3dDevice.Get(), d3dContext.Get(), captureError))
    {
        std::wcerr << L"Display capture could not start: " << captureError << L'\n';
        return 1;
    }

    mosaic::transport::TcpConnection connection;
    std::string error;
    if (!connection.Connect(host, static_cast<std::uint16_t>(parsedPort), error))
    {
        std::cerr << "Connection failed: " << error << '\n';
        return 1;
    }

    mosaic::protocol::PacketHeader hello{
        mosaic::protocol::MessageType::Hello,
        static_cast<std::uint32_t>(kAgentHello.size()), 1, 0
    };
    if (!connection.SendPacket(hello, kAgentHello, error))
    {
        std::cerr << "Handshake send failed: " << error << '\n';
        return 1;
    }

    mosaic::protocol::PacketHeader response{};
    std::vector<std::byte> payload;
    if (!connection.ReceivePacket(response, payload, error)
        || response.type != mosaic::protocol::MessageType::Welcome
        || payload.size() != kHostWelcome.size()
        || !std::equal(payload.begin(), payload.end(), kHostWelcome.begin()))
    {
        std::cerr << "Host handshake rejected: " << error << '\n';
        return 1;
    }

    std::cout << "Connected to Mosaic Host at " << host << ':'
              << parsedPort << ". Handshake successful.\n"
              << "Capturing primary display at " << capture.FrameWidth() << 'x'
              << capture.FrameHeight() << ". Encoded video transmission is not "
                 "implemented yet. Press Ctrl+C to disconnect.\n";

    std::uint64_t sequence = 2;
    std::uint64_t lastReportedFrames = 0;
    auto lastReport = std::chrono::steady_clock::now();
    auto nextHeartbeat = lastReport + std::chrono::seconds(2);

    while (connection.IsOpen())
    {
        const auto now = std::chrono::steady_clock::now();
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

            mosaic::protocol::PacketHeader pong{};
            payload.clear();
            if (!connection.ReceivePacket(pong, payload, error)
                || pong.type != mosaic::protocol::MessageType::Pong)
            {
                std::cerr << "Host heartbeat failed: " << error << '\n';
                break;
            }
            nextHeartbeat = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        }

        if (now - lastReport >= std::chrono::seconds(2))
        {
            const auto frames = capture.FramesReceived();
            std::cout << "Capture: " << capture.FrameWidth() << 'x'
                      << capture.FrameHeight() << ", "
                      << (frames - lastReportedFrames) / 2
                      << " frames/s (approx.), " << frames << " frames total.\n";
            lastReportedFrames = frames;
            lastReport = now;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    mosaic::protocol::PacketHeader goodbye{
        mosaic::protocol::MessageType::Goodbye, 0, sequence, 0
    };
    connection.SendPacket(goodbye, {}, error);
    capture.Stop();
    return 0;
}
