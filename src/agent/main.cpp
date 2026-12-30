#include "transport.h"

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

    void PrintUsage()
    {
        std::cout << "Mosaic Agent - connection test\n"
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
              << "This build validates connectivity only; video capture and "
                 "encoding are the next Agent milestone. Press Ctrl+C to disconnect.\n";

    std::uint64_t sequence = 2;
    while (connection.IsOpen())
    {
        std::this_thread::sleep_for(std::chrono::seconds(2));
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
    }

    mosaic::protocol::PacketHeader goodbye{
        mosaic::protocol::MessageType::Goodbye, 0, sequence, 0
    };
    connection.SendPacket(goodbye, {}, error);
    return 0;
}
