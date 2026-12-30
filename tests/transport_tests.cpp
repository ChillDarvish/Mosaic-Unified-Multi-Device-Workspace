#include "transport.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

int main()
{
    using namespace mosaic;
    using namespace mosaic::protocol;
    using namespace mosaic::transport;

    TcpListener listener;
    std::string error;
    if (!listener.Listen(0, error))
    {
        std::cerr << "FAIL: listener setup: " << error << '\n';
        return 1;
    }

    const auto port = listener.LocalPort();
    if (port == 0)
    {
        std::cerr << "FAIL: retrieve ephemeral listener port\n";
        return 1;
    }

    std::atomic<bool> serverPassed{ false };
    std::thread server([&]
    {
        std::string serverError;
        auto connection = listener.Accept(serverError);
        if (!connection.IsOpen())
        {
            std::cerr << "FAIL: accept: " << serverError << '\n';
            return;
        }

        PacketHeader incoming{};
        std::vector<std::byte> incomingPayload;
        if (!connection.ReceivePacket(incoming, incomingPayload, serverError))
        {
            std::cerr << "FAIL: server receive: " << serverError << '\n';
            return;
        }

        constexpr std::array<std::byte, 5> expected{
            std::byte{'M'}, std::byte{'O'}, std::byte{'S'},
            std::byte{'A'}, std::byte{'G'}
        };
        if (incoming.type != MessageType::Hello
            || incomingPayload.size() != expected.size()
            || !std::equal(incomingPayload.begin(), incomingPayload.end(), expected.begin()))
        {
            std::cerr << "FAIL: server received unexpected Hello packet\n";
            return;
        }

        constexpr std::array<std::byte, 6> response{
            std::byte{'W'}, std::byte{'E'}, std::byte{'L'},
            std::byte{'C'}, std::byte{'O'}, std::byte{'M'}
        };
        PacketHeader welcome{ MessageType::Welcome,
            static_cast<std::uint32_t>(response.size()), 2, 200 };
        if (!connection.SendPacket(welcome, response, serverError))
        {
            std::cerr << "FAIL: server send: " << serverError << '\n';
            return;
        }
        serverPassed.store(true);
    });

    TcpConnection client;
    if (!client.Connect("127.0.0.1", port, error))
    {
        std::cerr << "FAIL: client connect: " << error << '\n';
        listener.Close();
        server.join();
        return 1;
    }

    constexpr std::array<std::byte, 5> hello{
        std::byte{'M'}, std::byte{'O'}, std::byte{'S'},
        std::byte{'A'}, std::byte{'G'}
    };
    PacketHeader helloHeader{ MessageType::Hello,
        static_cast<std::uint32_t>(hello.size()), 1, 100 };
    if (!client.SendPacket(helloHeader, hello, error))
    {
        std::cerr << "FAIL: client send: " << error << '\n';
        client.Close();
        server.join();
        return 1;
    }

    PacketHeader receivedHeader{};
    std::vector<std::byte> receivedPayload;
    if (!client.ReceivePacket(receivedHeader, receivedPayload, error))
    {
        std::cerr << "FAIL: client receive: " << error << '\n';
        client.Close();
        server.join();
        return 1;
    }
    client.Close();
    server.join();

    constexpr std::array<std::byte, 6> expectedResponse{
        std::byte{'W'}, std::byte{'E'}, std::byte{'L'},
        std::byte{'C'}, std::byte{'O'}, std::byte{'M'}
    };
    if (!serverPassed.load()
        || receivedHeader.type != MessageType::Welcome
        || receivedHeader.sequence != 2
        || receivedPayload.size() != expectedResponse.size()
        || !std::equal(receivedPayload.begin(), receivedPayload.end(), expectedResponse.begin()))
    {
        std::cerr << "FAIL: client received unexpected Welcome packet\n";
        return 1;
    }

    std::cout << "TCP packet round-trip passed.\n";
    return 0;
}
