#include "network_server.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iostream>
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
}

HostNetworkServer::~HostNetworkServer()
{
    Stop();
}

bool HostNetworkServer::Start(std::uint16_t port, std::string& error)
{
    if (worker_.joinable())
    {
        error = "The Mosaic Host network server is already running.";
        return false;
    }
    if (!listener_.Listen(port, error))
        return false;

    port_ = listener_.LocalPort();
    stopping_.store(false);
    connected_.store(false);
    worker_ = std::thread(&HostNetworkServer::Run, this);
    return true;
}

void HostNetworkServer::Stop() noexcept
{
    stopping_.store(true);
    // Run polls with short timeouts; it owns each accepted connection and
    // exits without cross-thread socket closure.
    if (worker_.joinable())
        worker_.join();
    listener_.Close();
    connected_.store(false);
    port_ = 0;
}

bool HostNetworkServer::IsConnected() const noexcept
{
    return connected_.load();
}

std::uint16_t HostNetworkServer::Port() const noexcept
{
    return port_;
}

bool HostNetworkServer::QueueInputEvent(const mosaic::protocol::InputEvent& event)
{
    mosaic::protocol::EncodedInputEvent validation{};
    if (!mosaic::protocol::EncodeInputEvent(event, validation) || !connected_.load())
        return false;
    std::lock_guard<std::mutex> lock(inputMutex_);
    // Pointer motion is lossy by nature; keep only the newest queued move to
    // prevent a slow network from building a long trail of stale cursor events.
    if (event.kind == mosaic::protocol::InputKind::MouseMove && !pendingInput_.empty()
        && pendingInput_.back().kind == mosaic::protocol::InputKind::MouseMove)
        pendingInput_.back() = event;
    else if (pendingInput_.size() < 256)
        pendingInput_.push_back(event);
    return true;
}

bool HostNetworkServer::GetLatestVideoFrame(std::vector<std::byte>& encodedFrame,
    mosaic::protocol::VideoFrameDescriptor& descriptor, std::uint64_t& generation) const
{
    std::lock_guard<std::mutex> lock(frameMutex_);
    if (frameGeneration_ == generation || latestEncodedFrame_.empty())
        return false;
    encodedFrame = latestEncodedFrame_;
    descriptor = latestDescriptor_;
    generation = frameGeneration_;
    return true;
}

void HostNetworkServer::Run()
{
    while (!stopping_.load())
    {
        if (!listener_.WaitReadable(100))
            continue;

        std::string error;
        auto incoming = listener_.Accept(error);
        if (!incoming.IsOpen())
        {
            if (!stopping_.load())
                std::cerr << "Mosaic Host accept failed: " << error << '\n';
            continue;
        }

        // Do not let a client that connects and sends nothing stall shutdown.
        if (!incoming.WaitReadable(5000) || stopping_.load())
            continue;

        mosaic::protocol::PacketHeader header{};
        std::vector<std::byte> payload;
        if (!incoming.ReceivePacket(header, payload, error)
            || header.type != mosaic::protocol::MessageType::Hello
            || payload.size() != kAgentHello.size()
            || !std::equal(payload.begin(), payload.end(), kAgentHello.begin()))
        {
            std::cerr << "Rejected a client with an invalid Mosaic Agent handshake. "
                      << error << '\n';
            continue;
        }

        mosaic::protocol::PacketHeader welcome{
            mosaic::protocol::MessageType::Welcome,
            static_cast<std::uint32_t>(kHostWelcome.size()), 1, 0
        };
        if (!incoming.SendPacket(welcome, kHostWelcome, error))
        {
            std::cerr << "Could not send Mosaic Welcome: " << error << '\n';
            continue;
        }

        connected_.store(true);
        std::uint64_t lastSequence = header.sequence;
        std::uint64_t videoFramesReceived = 0;
        std::cout << "Mosaic Agent connected. Waiting for video frames.\n";
        hostSequence_ = 2;
        while (!stopping_.load() && incoming.IsOpen())
        {
            // Drain queued Host-to-Agent input before waiting for the next frame.
            for (;;)
            {
                mosaic::protocol::InputEvent event{};
                {
                    std::lock_guard<std::mutex> lock(inputMutex_);
                    if (pendingInput_.empty()) break;
                    event = pendingInput_.front();
                    pendingInput_.pop_front();
                }
                mosaic::protocol::EncodedInputEvent encoded{};
                if (!mosaic::protocol::EncodeInputEvent(event, encoded)) continue;
                mosaic::protocol::PacketHeader inputHeader{
                    mosaic::protocol::MessageType::InputEvent,
                    static_cast<std::uint32_t>(encoded.size()), hostSequence_++, 0
                };
                if (!incoming.SendPacket(inputHeader, encoded, error)) break;
            }
            if (!error.empty()) break;
            if (!incoming.WaitReadable(20))
                continue;

            mosaic::protocol::PacketHeader received{};
            std::vector<std::byte> body;
            if (!incoming.ReceivePacket(received, body, error))
                break;

            // Sequence numbers are strictly increasing within one Agent session.
            if (received.sequence <= lastSequence)
            {
                error = "Agent packet sequence number did not increase.";
                break;
            }
            lastSequence = received.sequence;

            switch (received.type)
            {
            case mosaic::protocol::MessageType::Goodbye:
                if (!body.empty()) error = "Goodbye packet unexpectedly contains a payload.";
                break;

            case mosaic::protocol::MessageType::Ping:
            {
                if (!body.empty())
                {
                    error = "Ping packet unexpectedly contains a payload.";
                    break;
                }
                mosaic::protocol::PacketHeader pong{
                    mosaic::protocol::MessageType::Pong, 0, received.sequence, 0
                };
                if (!incoming.SendPacket(pong, {}, error))
                    error = "Could not send heartbeat response: " + error;
                break;
            }

            case mosaic::protocol::MessageType::VideoFrame:
            {
                mosaic::protocol::VideoFrameDescriptor descriptor{};
                std::span<const std::byte> encodedFrame;
                if (!mosaic::protocol::DecodeVideoFramePayload(
                    body, descriptor, encodedFrame))
                {
                    error = "Rejected an invalid or empty VideoFrame payload.";
                    break;
                }

                if (descriptor.codec != mosaic::protocol::VideoCodec::Mjpeg)
                {
                    error = "This Host build currently accepts MJPEG frames only.";
                    break;
                }
                {
                    std::lock_guard<std::mutex> lock(frameMutex_);
                    latestEncodedFrame_.assign(encodedFrame.begin(), encodedFrame.end());
                    latestDescriptor_ = descriptor;
                    ++frameGeneration_;
                }

                ++videoFramesReceived;
                if (videoFramesReceived == 1 || videoFramesReceived % 120 == 0)
                {
                    const char* codec = descriptor.codec == mosaic::protocol::VideoCodec::H264
                        ? "H.264" : "MJPEG";
                    std::cout << "Agent video ingress: " << videoFramesReceived
                              << " frames; " << codec << ' '
                              << descriptor.width << 'x' << descriptor.height
                              << "; encoded image " << encodedFrame.size() << " bytes.\n";
                }
                break;
            }

            default:
                error = "Agent sent a message type that is not valid in this session.";
                break;
            }

            if (!error.empty())
                break;
            if (received.type == mosaic::protocol::MessageType::Goodbye)
                break;
        }

        if (!error.empty())
            std::cerr << "Mosaic Agent session ended: " << error << '\n';
        incoming.Close();
        { std::lock_guard<std::mutex> lock(inputMutex_); pendingInput_.clear(); }
        connected_.store(false);
        std::cout << "Mosaic Agent disconnected after " << videoFramesReceived
                  << " video frames.\n";
    }
}
