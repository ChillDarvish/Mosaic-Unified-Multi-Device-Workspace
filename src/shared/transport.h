#pragma once

#include "protocol.h"

#include <winsock2.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace mosaic::transport
{
    class TcpConnection final
    {
    public:
        TcpConnection() noexcept = default;
        explicit TcpConnection(SOCKET socket) noexcept;
        ~TcpConnection();

        TcpConnection(const TcpConnection&) = delete;
        TcpConnection& operator=(const TcpConnection&) = delete;
        TcpConnection(TcpConnection&& other) noexcept;
        TcpConnection& operator=(TcpConnection&& other) noexcept;

        [[nodiscard]] bool Connect(
            const std::string& host,
            std::uint16_t port,
            std::string& error);
        [[nodiscard]] bool SendPacket(
            const protocol::PacketHeader& header,
            std::span<const std::byte> payload,
            std::string& error) const;
        [[nodiscard]] bool ReceivePacket(
            protocol::PacketHeader& header,
            std::vector<std::byte>& payload,
            std::string& error) const;
        [[nodiscard]] bool IsOpen() const noexcept;
        [[nodiscard]] bool WaitReadable(std::uint32_t timeoutMs) const noexcept;
        void Close() noexcept;

    private:
        SOCKET socket_ = INVALID_SOCKET;
    };

    class TcpListener final
    {
    public:
        TcpListener() noexcept = default;
        ~TcpListener();

        TcpListener(const TcpListener&) = delete;
        TcpListener& operator=(const TcpListener&) = delete;

        [[nodiscard]] bool Listen(std::uint16_t port, std::string& error);
        [[nodiscard]] TcpConnection Accept(std::string& error) const;
        [[nodiscard]] bool IsOpen() const noexcept;
        [[nodiscard]] bool WaitReadable(std::uint32_t timeoutMs) const noexcept;
        [[nodiscard]] std::uint16_t LocalPort() const noexcept;
        void Close() noexcept;

    private:
        SOCKET socket_ = INVALID_SOCKET;
    };
}
