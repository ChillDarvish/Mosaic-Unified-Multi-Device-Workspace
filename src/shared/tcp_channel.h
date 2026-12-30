#pragma once

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace mosaic::net
{
    enum class IoResult
    {
        Success,
        Timeout,
        Closed,
        Error
    };

    [[nodiscard]] bool Startup(std::wstring& error);
    void Cleanup() noexcept;

    class TcpSocket final
    {
    public:
        TcpSocket() noexcept = default;
        explicit TcpSocket(SOCKET socket) noexcept;
        ~TcpSocket();

        TcpSocket(const TcpSocket&) = delete;
        TcpSocket& operator=(const TcpSocket&) = delete;

        TcpSocket(TcpSocket&& other) noexcept;
        TcpSocket& operator=(TcpSocket&& other) noexcept;

        [[nodiscard]] bool Connect(
            std::wstring_view host,
            std::uint16_t port,
            std::wstring& error);

        [[nodiscard]] IoResult SendAll(
            std::span<const std::byte> bytes,
            std::wstring& error) const noexcept;

        [[nodiscard]] IoResult ReceiveExact(
            std::span<std::byte> bytes,
            std::uint32_t timeoutMilliseconds,
            std::wstring& error) const noexcept;

        void Close() noexcept;
        [[nodiscard]] bool IsOpen() const noexcept;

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

        [[nodiscard]] bool Listen(std::uint16_t port, std::wstring& error);
        [[nodiscard]] IoResult Accept(
            TcpSocket& client,
            std::uint32_t timeoutMilliseconds,
            std::wstring& error) const noexcept;

        [[nodiscard]] std::uint16_t BoundPort() const noexcept;
        void Close() noexcept;

    private:
        SOCKET socket_ = INVALID_SOCKET;
    };
}
