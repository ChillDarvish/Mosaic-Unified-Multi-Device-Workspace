#include "tcp_channel.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <iostream>
#include <thread>

namespace
{
    void Check(bool condition, const char* description, int& failures)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << description << '\n';
            ++failures;
        }
    }
}

int main()
{
    int failures = 0;
    std::wstring error;
    if (!mosaic::net::Startup(error))
    {
        std::wcerr << error << L'\n';
        return 1;
    }

    {
        mosaic::net::TcpListener listener;
        const bool listening = listener.Listen(0, error);
        Check(listening, "bind a TCP listener to an ephemeral port", failures);

        const auto port = listening ? listener.BoundPort() : 0;
        Check(port != 0, "retrieve the ephemeral listener port", failures);

        std::atomic<bool> serverSucceeded{false};
        std::thread serverThread([&]()
        {
            mosaic::net::TcpSocket remote;
            std::wstring serverError;
            if (listener.Accept(remote, 5000, serverError)
                != mosaic::net::IoResult::Success)
            {
                return;
            }

            std::array<std::byte, 8> received{};
            if (remote.ReceiveExact(received, 5000, serverError)
                != mosaic::net::IoResult::Success)
            {
                return;
            }

            if (remote.SendAll(received, serverError)
                != mosaic::net::IoResult::Success)
            {
                return;
            }

            serverSucceeded.store(true);
        });

        mosaic::net::TcpSocket client;
        const bool connected = port != 0
            && client.Connect(L"127.0.0.1", port, error);
        Check(connected, "connect to the loopback listener", failures);

        const std::array<std::byte, 8> sent{
            std::byte{0x4D}, std::byte{0x4F}, std::byte{0x53}, std::byte{0x43},
            std::byte{0x01}, std::byte{0x02}, std::byte{0x03}, std::byte{0x04}
        };
        std::array<std::byte, 8> received{};

        bool roundTrip = false;
        if (connected
            && client.SendAll(sent, error) == mosaic::net::IoResult::Success
            && client.ReceiveExact(received, 5000, error) == mosaic::net::IoResult::Success)
        {
            roundTrip = received == sent;
        }

        Check(roundTrip, "send and receive an exact-length TCP payload", failures);
        serverThread.join();
        Check(serverSucceeded.load(), "complete the server-side echo", failures);
    }

    mosaic::net::Cleanup();

    if (failures != 0)
    {
        std::cerr << failures << " TCP transport test(s) failed.\n";
        return 1;
    }

    std::cout << "All Mosaic TCP transport tests passed.\n";
    return 0;
}
