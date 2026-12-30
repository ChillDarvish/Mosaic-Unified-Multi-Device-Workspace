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
    if (worker_.joinable())
        worker_.join();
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
                std::cerr << "Mosaic Host accept failed: " << error << '\n';
            return;
        }

        if (!incoming.WaitReadable(5000))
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

        {
            std::lock_guard lock(connectionMutex_);
            connection_ = std::move(incoming);
        }
        connected_.store(true);
        std::cout << "Mosaic Agent connected.\n";

        while (!stopping_.load())
        {
            mosaic::protocol::PacketHeader received{};
            std::vector<std::byte> body;
            bool receivedPacket = false;
            {
                // ReceivePacket blocks, so Stop closes this socket under the same
                // mutex to interrupt the read during application shutdown.
                std::lock_guard lock(connectionMutex_);
                if (!connection_.IsOpen())
                    break;
                receivedPacket = connection_.ReceivePacket(received, body, error);
            }
            if (!receivedPacket)
                break;

            if (received.type == mosaic::protocol::MessageType::Goodbye)
                break;

            if (received.type == mosaic::protocol::MessageType::Ping)
            {
                mosaic::protocol::PacketHeader pong{
                    mosaic::protocol::MessageType::Pong, 0, received.sequence, 0
                };
                std::lock_guard lock(connectionMutex_);
                if (!connection_.SendPacket(pong, {}, error))
                    break;
            }
        }

        {
            std::lock_guard lock(connectionMutex_);
            connection_.Close();
        }
        connected_.store(false);
        std::cout << "Mosaic Agent disconnected.\n";
    }
}
