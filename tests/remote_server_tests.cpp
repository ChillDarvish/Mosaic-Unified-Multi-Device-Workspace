#include "remote_server.h"
#include "protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>

namespace
{
    using namespace mosaic::protocol;

    void Check(bool condition, const char* description, int& failures)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << description << '\n';
            ++failures;
        }
    }

    bool SendPacket(mosaic::net::TcpSocket& socket,
        const PacketHeader& header, std::span<const std::byte> payload,
        std::wstring& error)
    {
        EncodedHeader encoded{};
        if (!EncodeHeader(header, encoded) || header.payloadSize != payload.size())
            return false;

        if (socket.SendAll(encoded, error) != mosaic::net::IoResult::Success)
            return false;
        return payload.empty()
            || socket.SendAll(payload, error) == mosaic::net::IoResult::Success;
    }

    bool ReceivePacketHeader(mosaic::net::TcpSocket& socket,
        PacketHeader& header, std::wstring& error)
    {
        EncodedHeader encoded{};
        if (socket.ReceiveExact(encoded, 5000, error)
            != mosaic::net::IoResult::Success)
        {
            return false;
        }
        return DecodeHeader(encoded, header);
    }
}

int main()
{
    int failures = 0;
    std::wstring error;
    RemoteServer server;

    Check(server.Start(0, error), "start the Host server on an ephemeral port", failures);
    const auto port = server.Port();
    Check(port != 0, "retrieve the Host's assigned TCP port", failures);

    mosaic::net::TcpSocket client;
    Check(port != 0 && client.Connect(L"127.0.0.1", port, error),
        "connect an Agent to the Host", failures);

    if (client.IsOpen())
    {
        HelloPayload hello{};
        hello.deviceId[0] = std::byte{0xA5};
        hello.sourceWidth = 1920;
        hello.sourceHeight = 1080;
        hello.maximumFramesPerSecond = 60;
        hello.supportedCodecs = 0; // This test intentionally has no encoder.

        EncodedHelloPayload helloBytes{};
        Check(EncodeHelloPayload(hello, helloBytes), "encode Agent Hello", failures);

        const PacketHeader helloHeader{
            MessageType::Hello,
            static_cast<std::uint32_t>(helloBytes.size()),
            1,
            100
        };
        Check(SendPacket(client, helloHeader, helloBytes, error),
            "send Agent Hello", failures);

        PacketHeader welcomeHeader{};
        EncodedWelcomePayload welcomeBytes{};
        WelcomePayload welcome{};
        const bool receivedWelcome =
            ReceivePacketHeader(client, welcomeHeader, error)
            && welcomeHeader.type == MessageType::Welcome
            && welcomeHeader.payloadSize == kWelcomePayloadSize
            && client.ReceiveExact(welcomeBytes, 5000, error)
                == mosaic::net::IoResult::Success
            && DecodeWelcomePayload(welcomeBytes, welcome);

        Check(receivedWelcome, "receive the Host Welcome packet", failures);
        if (receivedWelcome)
        {
            Check(welcome.streamId != 0 && welcome.codec == VideoCodec::None,
                "accept a control session without claiming a video codec", failures);

            const PacketHeader ping{MessageType::Ping, 0, 2, 200};
            Check(SendPacket(client, ping, {}, error), "send Ping", failures);

            PacketHeader pong{};
            const bool receivedPong = ReceivePacketHeader(client, pong, error)
                && pong.type == MessageType::Pong
                && pong.sequence == ping.sequence
                && pong.payloadSize == 0;
            Check(receivedPong, "receive the matching Pong", failures);

            const PacketHeader goodbye{MessageType::Goodbye, 0, 3, 300};
            Check(SendPacket(client, goodbye, {}, error), "send Goodbye", failures);
        }
    }

    client.Close();
    server.Stop();

    if (failures != 0)
    {
        if (!error.empty())
            std::wcerr << error << L'\n';
        std::cerr << failures << " Host/Agent integration test(s) failed.\n";
        return 1;
    }

    std::cout << "All Mosaic Host/Agent control-channel tests passed.\n";
    return 0;
}
