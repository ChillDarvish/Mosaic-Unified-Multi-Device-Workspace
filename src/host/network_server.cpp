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
                std::cerr << "Mosaic Host accept failed: " << error << '\\n';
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
                      << error << '\\n';
            continue;
        }

        mosaic::protocol::PacketHeader welcome{
            mosaic::protocol::MessageType::Welcome,
            static_cast<std::uint32_t>(kHostWelcome.size()), 1, 0
        };
        if (!incoming.SendPacket(welcome, kHostWelcome, error))
        {
            std::cerr << "Could not send Mosaic Welcome: " << error << '\\n';
            continue;
        }

        connected_.store(true);
        std::cout << "Mosaic Agent connected.\\n";
        while (!stopping_.load() && incoming.IsOpen())
        {
            if (!incoming.WaitReadable(100))
                continue;

            mosaic::protocol::PacketHeader received{};
            std::vector<std::byte> body;
            if (!incoming.ReceivePacket(received, body, error))
                break;

            if (received.type == mosaic::protocol::MessageType::Goodbye)
                break;
            if (received.type == mosaic::protocol::MessageType::Ping)
            {
                mosaic::protocol::PacketHeader pong{
                    mosaic::protocol::MessageType::Pong, 0, received.sequence, 0
                };
                if (!incoming.SendPacket(pong, {}, error))
                    break;
            }
        }

        incoming.Close();
        connected_.store(false);
        std::cout << "Mosaic Agent disconnected.\\n";
    }
}
