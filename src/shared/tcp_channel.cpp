#include "tcp_channel.h"

#include <algorithm>
#include <climits>
#include <utility>
#include <windows.h>

namespace mosaic::net
{
    namespace
    {
        std::wstring SocketError(const wchar_t* operation)
        {
            return std::wstring(operation) + L" failed (Winsock "
                + std::to_wstring(WSAGetLastError()) + L").";
        }

        bool WaitForSocket(SOCKET socket, bool writable,
            std::uint32_t timeoutMilliseconds, std::uint64_t deadline,
            std::wstring& error) noexcept
        {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(socket, &set);

            timeval timeout{};
            timeval* timeoutPointer = &timeout;
            if (timeoutMilliseconds == INFINITE)
            {
                timeoutPointer = nullptr;
            }
            else
            {
                const auto now = GetTickCount64();
                const auto remaining = now >= deadline
                    ? 0ull
                    : deadline - now;
                timeout.tv_sec = static_cast<long>(remaining / 1000ull);
                timeout.tv_usec = static_cast<long>((remaining % 1000ull) * 1000ull);
            }

            const int selected = writable
                ? select(0, nullptr, &set, nullptr, timeoutPointer)
                : select(0, &set, nullptr, nullptr, timeoutPointer);

            if (selected > 0)
                return true;
            if (selected == 0)
                return false;

            error = SocketError(L"select");
            return false;
        }
    }

    bool Startup(std::wstring& error)
    {
        WSADATA data{};
        const int result = WSAStartup(MAKEWORD(2, 2), &data);
        if (result != 0)
        {
            error = L"WSAStartup failed (Winsock " + std::to_wstring(result) + L").";
            return false;
        }

        if (LOBYTE(data.wVersion) != 2 || HIBYTE(data.wVersion) != 2)
        {
            WSACleanup();
            error = L"Winsock 2.2 is not available.";
            return false;
        }

        return true;
    }

    void Cleanup() noexcept
    {
        WSACleanup();
    }

    TcpSocket::TcpSocket(SOCKET socket) noexcept
        : socket_(socket)
    {
    }

    TcpSocket::~TcpSocket()
    {
        Close();
    }

    TcpSocket::TcpSocket(TcpSocket&& other) noexcept
        : socket_(std::exchange(other.socket_, INVALID_SOCKET))
    {
    }

    TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept
    {
        if (this != &other)
        {
            Close();
            socket_ = std::exchange(other.socket_, INVALID_SOCKET);
        }
        return *this;
    }

    bool TcpSocket::Connect(
        std::wstring_view host,
        std::uint16_t port,
        std::wstring& error)
    {
        Close();

        const std::wstring hostString(host);
        const std::wstring service = std::to_wstring(port);

        ADDRINFOW hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        PADDRINFOW addresses = nullptr;
        const int resolveResult = GetAddrInfoW(
            hostString.c_str(), service.c_str(), &hints, &addresses);
        if (resolveResult != 0)
        {
            error = L"Could not resolve Host name (Winsock "
                + std::to_wstring(resolveResult) + L").";
            return false;
        }

        for (auto* address = addresses; address != nullptr; address = address->ai_next)
        {
            SOCKET candidate = socket(
                address->ai_family, address->ai_socktype, address->ai_protocol);
            if (candidate == INVALID_SOCKET)
                continue;

            if (connect(candidate, address->ai_addr,
                static_cast<int>(address->ai_addrlen)) == 0)
            {
                socket_ = candidate;
                break;
            }

            closesocket(candidate);
        }

        FreeAddrInfoW(addresses);

        if (socket_ == INVALID_SOCKET)
        {
            error = SocketError(L"TCP connect");
            return false;
        }

        return true;
    }

    IoResult TcpSocket::SendAll(
        std::span<const std::byte> bytes,
        std::wstring& error) const noexcept
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = L"Cannot send: socket is closed.";
            return IoResult::Error;
        }

        std::size_t sent = 0;
        while (sent < bytes.size())
        {
            const auto remaining = bytes.size() - sent;
            const int chunk = static_cast<int>(
                std::min<std::size_t>(remaining, static_cast<std::size_t>(INT_MAX)));
            const int result = send(
                socket_,
                reinterpret_cast<const char*>(bytes.data() + sent),
                chunk,
                0);

            if (result == 0)
                return IoResult::Closed;
            if (result == SOCKET_ERROR)
            {
                error = SocketError(L"send");
                return IoResult::Error;
            }

            sent += static_cast<std::size_t>(result);
        }

        return IoResult::Success;
    }

    IoResult TcpSocket::ReceiveExact(
        std::span<std::byte> bytes,
        std::uint32_t timeoutMilliseconds,
        std::wstring& error) const noexcept
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = L"Cannot receive: socket is closed.";
            return IoResult::Error;
        }

        const std::uint64_t deadline = timeoutMilliseconds == INFINITE
            ? INFINITE
            : GetTickCount64() + timeoutMilliseconds;

        std::size_t received = 0;
        while (received < bytes.size())
        {
            if (!WaitForSocket(socket_, false, timeoutMilliseconds, deadline, error))
            {
                if (!error.empty())
                    return IoResult::Error;

                // A timeout is retryable only when no bytes were consumed. If a
                // packet was partially read, the caller must close the stream.
                if (received == 0)
                    return IoResult::Timeout;

                error = L"TCP receive timed out in the middle of a message.";
                return IoResult::Error;
            }

            const auto remaining = bytes.size() - received;
            const int chunk = static_cast<int>(
                std::min<std::size_t>(remaining, static_cast<std::size_t>(INT_MAX)));
            const int result = recv(
                socket_,
                reinterpret_cast<char*>(bytes.data() + received),
                chunk,
                0);

            if (result == 0)
                return IoResult::Closed;
            if (result == SOCKET_ERROR)
            {
                const int code = WSAGetLastError();
                if (code == WSAEWOULDBLOCK || code == WSAETIMEDOUT)
                {
                    if (timeoutMilliseconds != INFINITE
                        && GetTickCount64() >= deadline)
                    {
                        return IoResult::Timeout;
                    }
                    continue;
                }

                error = L"recv failed (Winsock " + std::to_wstring(code) + L").";
                return IoResult::Error;
            }

            received += static_cast<std::size_t>(result);
        }

        return IoResult::Success;
    }

    void TcpSocket::Close() noexcept
    {
        if (socket_ != INVALID_SOCKET)
        {
            shutdown(socket_, SD_BOTH);
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }

    bool TcpSocket::IsOpen() const noexcept
    {
        return socket_ != INVALID_SOCKET;
    }

    TcpListener::~TcpListener()
    {
        Close();
    }

    bool TcpListener::Listen(std::uint16_t port, std::wstring& error)
    {
        Close();

        SOCKET candidate = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (candidate == INVALID_SOCKET)
        {
            error = SocketError(L"TCP listener socket");
            return false;
        }

        BOOL reuseAddress = TRUE;
        setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR,
            reinterpret_cast<const char*>(&reuseAddress), sizeof(reuseAddress));

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_ANY);

        if (bind(candidate, reinterpret_cast<const sockaddr*>(&address),
            sizeof(address)) == SOCKET_ERROR)
        {
            error = SocketError(L"TCP bind");
            closesocket(candidate);
            return false;
        }

        if (listen(candidate, SOMAXCONN) == SOCKET_ERROR)
        {
            error = SocketError(L"TCP listen");
            closesocket(candidate);
            return false;
        }

        socket_ = candidate;
        return true;
    }

    IoResult TcpListener::Accept(
        TcpSocket& client,
        std::uint32_t timeoutMilliseconds,
        std::wstring& error) const noexcept
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = L"TCP listener is closed.";
            return IoResult::Error;
        }

        const std::uint64_t deadline = timeoutMilliseconds == INFINITE
            ? INFINITE
            : GetTickCount64() + timeoutMilliseconds;

        if (!WaitForSocket(socket_, false, timeoutMilliseconds, deadline, error))
        {
            if (!error.empty())
                return IoResult::Error;
            return IoResult::Timeout;
        }

        SOCKET accepted = accept(socket_, nullptr, nullptr);
        if (accepted == INVALID_SOCKET)
        {
            const int code = WSAGetLastError();
            if (code == WSAEWOULDBLOCK)
                return IoResult::Timeout;
            error = L"TCP accept failed (Winsock " + std::to_wstring(code) + L").";
            return IoResult::Error;
        }

        client = TcpSocket(accepted);
        return IoResult::Success;
    }

    std::uint16_t TcpListener::BoundPort() const noexcept
    {
        if (socket_ == INVALID_SOCKET)
            return 0;

        sockaddr_in address{};
        int addressLength = sizeof(address);
        if (getsockname(socket_, reinterpret_cast<sockaddr*>(&address),
            &addressLength) == SOCKET_ERROR)
        {
            return 0;
        }

        return ntohs(address.sin_port);
    }

    void TcpListener::Close() noexcept
    {
        if (socket_ != INVALID_SOCKET)
        {
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }
}
