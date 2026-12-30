#include "protocol.h"
#include "tcp_channel.h"

#include <windows.h>
#include <objbase.h>

#include <array>
#include <cstddef>
#include <cwchar>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    using mosaic::net::IoResult;
    using mosaic::net::TcpSocket;
    using namespace mosaic::protocol;

    void ShowUsage()
    {
        std::wcout
            << L"Mosaic Agent - protocol connection test\n\n"
            << L"Usage:\n"
            << L"  mosaic-agent.exe --host <host-or-ip> [--port <port>]\n\n"
            << L"Default port: 47890\n";
    }

    std::uint64_t QpcTimestamp100ns() noexcept
    {
        LARGE_INTEGER counter{};
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceCounter(&counter)
            || !QueryPerformanceFrequency(&frequency)
            || frequency.QuadPart <= 0)
        {
            return GetTickCount64() * 10000ull;
        }

        return static_cast<std::uint64_t>(
            static_cast<long double>(counter.QuadPart) * 10000000.0L
            / static_cast<long double>(frequency.QuadPart));
    }

    bool SendPacket(TcpSocket& socket, const PacketHeader& header,
        std::span<const std::byte> payload, std::wstring& error)
    {
        EncodedHeader encoded{};
        if (!EncodeHeader(header, encoded) || header.payloadSize != payload.size())
        {
            error = L"Could not encode outgoing protocol packet.";
            return false;
        }

        if (socket.SendAll(encoded, error) != IoResult::Success)
            return false;

        return payload.empty()
            || socket.SendAll(payload, error) == IoResult::Success;
    }

    bool ReceiveHeader(TcpSocket& socket, PacketHeader& header, std::wstring& error)
    {
        EncodedHeader encoded{};
        if (socket.ReceiveExact(encoded, 5000, error) != IoResult::Success)
        {
            if (error.empty())
                error = L"Timed out or disconnected while waiting for the Host.";
            return false;
        }

        if (!DecodeHeader(encoded, header))
        {
            error = L"Host sent an invalid or unsupported protocol header.";
            return false;
        }

        return true;
    }
}

int wmain(int argc, wchar_t** argv)
{
    std::wstring host;
    std::uint16_t port = 47890;

    for (int index = 1; index < argc; ++index)
    {
        const std::wstring argument = argv[index];
        if (argument == L"--host" && index + 1 < argc)
        {
            host = argv[++index];
        }
        else if (argument == L"--port" && index + 1 < argc)
        {
            wchar_t* end = nullptr;
            const unsigned long parsed = std::wcstoul(argv[++index], &end, 10);
            if (end == argv[index] || *end != L'\0' || parsed == 0 || parsed > 65535)
            {
                std::wcerr << L"Invalid port. Use a value from 1 to 65535.\n";
                return 2;
            }
            port = static_cast<std::uint16_t>(parsed);
        }
        else if (argument == L"--help" || argument == L"-h")
        {
            ShowUsage();
            return 0;
        }
        else
        {
            ShowUsage();
            return 2;
        }
    }

    if (host.empty())
    {
        ShowUsage();
        return 2;
    }

    std::wstring error;
    if (!mosaic::net::Startup(error))
    {
        std::wcerr << error << L"\n";
        return 1;
    }

    int exitCode = 1;
    {
        TcpSocket socket;
        if (!socket.Connect(host, port, error))
        {
            std::wcerr << error << L"\n";
        }
        else
        {
            DEVMODEW displayMode{};
            displayMode.dmSize = sizeof(displayMode);
            if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &displayMode))
            {
                displayMode.dmPelsWidth = static_cast<DWORD>(GetSystemMetrics(SM_CXSCREEN));
                displayMode.dmPelsHeight = static_cast<DWORD>(GetSystemMetrics(SM_CYSCREEN));
            }

            GUID guid{};
            if (FAILED(CoCreateGuid(&guid)))
            {
                std::wcerr << L"Could not create a device identifier.\n";
            }
            else
            {
                HelloPayload hello{};
                static_assert(sizeof(guid) == 16);
                const auto* guidBytes = reinterpret_cast<const std::byte*>(&guid);
                for (std::size_t i = 0; i < hello.deviceId.size(); ++i)
                    hello.deviceId[i] = guidBytes[i];

                hello.sourceWidth = displayMode.dmPelsWidth;
                hello.sourceHeight = displayMode.dmPelsHeight;
                hello.maximumFramesPerSecond = 60;

                // No video encoder has been implemented yet. Advertising an
                // empty codec set keeps the handshake honest while TCP framing
                // and control-channel behaviour are brought up.
                hello.supportedCodecs = 0;

                EncodedHelloPayload helloBytes{};
                if (!EncodeHelloPayload(hello, helloBytes))
                {
                    std::wcerr << L"Could not create a valid Hello payload.\n";
                }
                else
                {
                    const PacketHeader helloHeader{
                        MessageType::Hello,
                        static_cast<std::uint32_t>(helloBytes.size()),
                        1,
                        QpcTimestamp100ns()
                    };

                    if (!SendPacket(socket, helloHeader, helloBytes, error))
                    {
                        std::wcerr << L"Could not send Hello: " << error << L"\n";
                    }
                    else
                    {
                        PacketHeader welcomeHeader{};
                        EncodedWelcomePayload welcomeBytes{};
                        WelcomePayload welcome{};

                        if (!ReceiveHeader(socket, welcomeHeader, error)
                            || welcomeHeader.type != MessageType::Welcome
                            || welcomeHeader.payloadSize != kWelcomePayloadSize
                            || socket.ReceiveExact(welcomeBytes, 5000, error) != IoResult::Success
                            || !DecodeWelcomePayload(welcomeBytes, welcome))
                        {
                            std::wcerr << L"Host handshake failed: " << error << L"\n";
                        }
                        else
                        {
                            const ULONGLONG pingStart = GetTickCount64();
                            const PacketHeader ping{
                                MessageType::Ping, 0, 2, QpcTimestamp100ns()
                            };

                            if (!SendPacket(socket, ping, {}, error))
                            {
                                std::wcerr << L"Could not send Ping: " << error << L"\n";
                            }
                            else
                            {
                                PacketHeader pong{};
                                if (!ReceiveHeader(socket, pong, error)
                                    || pong.type != MessageType::Pong
                                    || pong.sequence != ping.sequence
                                    || pong.payloadSize != 0)
                                {
                                    std::wcerr << L"Host keepalive failed: " << error << L"\n";
                                }
                                else
                                {
                                    const auto roundTripMs = GetTickCount64() - pingStart;
                                    std::wcout << L"Connected to Mosaic Host at "
                                        << host << L":" << port << L"\n";
                                    std::wcout << L"Handshake accepted. Stream ID: "
                                        << welcome.streamId << L"\n";
                                    std::wcout << L"Control-channel ping: "
                                        << roundTripMs << L" ms\n";

                                    if (welcome.codec == VideoCodec::None)
                                    {
                                        std::wcout << L"No video codec negotiated: "
                                            << L"screen capture and encoding are not "
                                            << L"implemented yet.\n";
                                    }
                                    else
                                    {
                                        std::wcout << L"Negotiated video mode: "
                                            << welcome.width << L"x" << welcome.height
                                            << L" at " << welcome.framesPerSecond << L" FPS.\n";
                                    }

                                    const PacketHeader goodbye{
                                        MessageType::Goodbye, 0, 3, QpcTimestamp100ns()
                                    };
                                    if (SendPacket(socket, goodbye, {}, error))
                                        exitCode = 0;
                                    else
                                        std::wcerr << L"Could not send Goodbye: " << error << L"\n";
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    mosaic::net::Cleanup();
    return exitCode;
}
