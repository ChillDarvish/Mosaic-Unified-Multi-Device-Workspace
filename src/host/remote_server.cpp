#include "remote_server.h"

#include "protocol.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <span>
#include <utility>

namespace
{
    using mosaic::net::IoResult;
    using mosaic::net::TcpSocket;
    using namespace mosaic::protocol;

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

    IoResult ReadHeader(TcpSocket& socket, PacketHeader& header,
        std::uint32_t timeoutMilliseconds, std::wstring& error)
    {
        EncodedHeader encoded{};
        const auto result = socket.ReceiveExact(encoded, timeoutMilliseconds, error);
        if (result != IoResult::Success)
            return result;

        if (!DecodeHeader(encoded, header))
        {
            error = L"Agent sent an invalid or unsupported packet header.";
            return IoResult::Error;
        }

        return IoResult::Success;
    }

    bool SendPacket(TcpSocket& socket, const PacketHeader& header,
        std::span<const std::byte> payload, std::wstring& error)
    {
        EncodedHeader encoded{};
        if (!EncodeHeader(header, encoded)
            || header.payloadSize != payload.size())
        {
            error = L"Host attempted to send an invalid protocol packet.";
            return false;
        }

        if (socket.SendAll(encoded, error) != IoResult::Success)
            return false;

        return payload.empty()
            || socket.SendAll(payload, error) == IoResult::Success;
    }
}

RemoteServer::~RemoteServer()
{
    Stop();
}

bool RemoteServer::Start(std::uint16_t port, std::wstring& error)
{
    if (!stopping_.load() || worker_.joinable())
    {
        error = L"Remote server is already running.";
        return false;
    }

    if (!mosaic::net::Startup(error))
        return false;
    winsockStarted_ = true;

    if (!listener_.Listen(port, error))
    {
        mosaic::net::Cleanup();
        winsockStarted_ = false;
        return false;
    }

    stopping_.store(false);
    SetStatus(L"Listening on port " + std::to_wstring(port)
        + L" (unauthenticated; trusted LAN only)");

    try
    {
        worker_ = std::thread(&RemoteServer::Worker, this);
    }
    catch (...)
    {
        stopping_.store(true);
        listener_.Close();
        mosaic::net::Cleanup();
        winsockStarted_ = false;
        error = L"Could not start the network listener thread.";
        SetStatus(L"Network failed to start");
        return false;
    }

    return true;
}

void RemoteServer::Stop() noexcept
{
    stopping_.store(true);

    if (worker_.joinable())
        worker_.join();

    listener_.Close();

    if (winsockStarted_)
    {
        mosaic::net::Cleanup();
        winsockStarted_ = false;
    }

    SetStatus(L"Network disabled");
}

std::wstring RemoteServer::Status() const
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}

std::uint16_t RemoteServer::Port() const noexcept
{
    return listener_.BoundPort();
}

void RemoteServer::SetStatus(std::wstring status)
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    status_ = std::move(status);
}

void RemoteServer::Worker() noexcept
{
    SetStatus(L"Listening (waiting for Agent)");

    while (!stopping_.load())
    {
        TcpSocket client;
        std::wstring error;
        const auto result = listener_.Accept(client, 250, error);

        if (result == IoResult::Timeout)
            continue;

        if (result == IoResult::Error)
        {
            if (!stopping_.load())
                SetStatus(L"Listener error: " + error);
            continue;
        }

        if (result == IoResult::Success)
            HandleClient(client);

        if (!stopping_.load())
            SetStatus(L"Listening (waiting for Agent)");
    }
}

void RemoteServer::HandleClient(TcpSocket& client) noexcept
{
    SetStatus(L"Agent connected; waiting for Hello");

    std::wstring error;
    PacketHeader helloHeader{};
    const auto helloResult = ReadHeader(client, helloHeader, 5000, error);
    if (helloResult != IoResult::Success
        || helloHeader.type != MessageType::Hello
        || helloHeader.payloadSize != kHelloPayloadSize)
    {
        SetStatus(error.empty()
            ? L"Rejected client: expected a valid Hello packet"
            : L"Rejected client: " + error);
        return;
    }

    EncodedHelloPayload helloBytes{};
    if (client.ReceiveExact(helloBytes, 5000, error) != IoResult::Success)
    {
        SetStatus(L"Rejected client: incomplete Hello payload");
        return;
    }

    HelloPayload hello{};
    if (!DecodeHelloPayload(helloBytes, hello))
    {
        SetStatus(L"Rejected client: invalid Hello payload");
        return;
    }

    WelcomePayload welcome{};
    welcome.streamId = GetTickCount64();
    if (welcome.streamId == 0)
        welcome.streamId = 1;

    if ((hello.supportedCodecs & kCodecH264) != 0)
    {
        welcome.codec = VideoCodec::H264;
    }
    else if ((hello.supportedCodecs & kCodecHevc) != 0)
    {
        welcome.codec = VideoCodec::Hevc;
    }
    else
    {
        // The current Agent has no encoder yet. A successful control-channel
        // handshake is still useful, but it must not pretend video is active.
        welcome.codec = VideoCodec::None;
    }

    if (welcome.codec != VideoCodec::None)
    {
        welcome.width = hello.sourceWidth;
        welcome.height = hello.sourceHeight;
        welcome.framesPerSecond = std::min<std::uint16_t>(
            hello.maximumFramesPerSecond, 30);
    }

    EncodedWelcomePayload welcomeBytes{};
    if (!EncodeWelcomePayload(welcome, welcomeBytes))
    {
        SetStatus(L"Host could not construct a valid Welcome payload");
        return;
    }

    const PacketHeader welcomeHeader{
        MessageType::Welcome,
        static_cast<std::uint32_t>(welcomeBytes.size()),
        helloHeader.sequence,
        QpcTimestamp100ns()
    };

    if (!SendPacket(client, welcomeHeader, welcomeBytes, error))
    {
        SetStatus(L"Could not send Welcome packet: " + error);
        return;
    }

    if (welcome.codec == VideoCodec::None)
    {
        SetStatus(L"Agent paired; no video codec negotiated (encoder not implemented)");
    }
    else
    {
        SetStatus(L"Agent paired; negotiated stream is awaiting video implementation");
    }

    while (!stopping_.load())
    {
        PacketHeader incoming{};
        error.clear();
        const auto result = ReadHeader(client, incoming, 250, error);

        if (result == IoResult::Timeout)
            continue;
        if (result == IoResult::Closed)
        {
            SetStatus(L"Agent disconnected");
            return;
        }
        if (result == IoResult::Error)
        {
            SetStatus(L"Agent disconnected: " + error);
            return;
        }

        if (incoming.payloadSize != 0)
        {
            SetStatus(L"Rejected Agent packet: unexpected payload");
            return;
        }

        if (incoming.type == MessageType::Ping)
        {
            const PacketHeader pong{
                MessageType::Pong, 0, incoming.sequence, QpcTimestamp100ns()
            };
            if (!SendPacket(client, pong, {}, error))
            {
                SetStatus(L"Agent disconnected while sending Pong");
                return;
            }
        }
        else if (incoming.type == MessageType::Goodbye)
        {
            SetStatus(L"Agent disconnected cleanly");
            return;
        }
        else
        {
            SetStatus(L"Rejected Agent packet: unexpected message type");
            return;
        }
    }
}
