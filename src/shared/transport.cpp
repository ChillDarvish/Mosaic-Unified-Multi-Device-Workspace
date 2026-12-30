#include "transport.h"

#include <ws2tcpip.h>

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace mosaic::transport
{
    namespace
    {
        bool EnsureWinsock(std::string& error)
        {
            static const int startupResult = [] {
                WSADATA data{};
                return WSAStartup(MAKEWORD(2, 2), &data);
            }();

            if (startupResult != 0)
            {
                error = "WSAStartup failed with code " + std::to_string(startupResult) + ".";
                return false;
            }
            return true;
        }

        bool SendAll(SOCKET socket, const char* data, std::size_t size,
            std::string& error)
        {
            std::size_t sent = 0;
            while (sent < size)
            {
                const int chunk = static_cast<int>(std::min<std::size_t>(
                    size - sent, static_cast<std::size_t>(std::numeric_limits<int>::max())));
                const int result = send(socket, data + sent, chunk, 0);
                if (result == SOCKET_ERROR || result == 0)
                {
                    error = "TCP send failed with Winsock error "
                        + std::to_string(WSAGetLastError()) + ".";
                    return false;
                }
                sent += static_cast<std::size_t>(result);
            }
            return true;
        }

        bool ReceiveAll(SOCKET socket, char* data, std::size_t size,
            std::string& error)
        {
            std::size_t received = 0;
            while (received < size)
            {
                const int chunk = static_cast<int>(std::min<std::size_t>(
                    size - received, static_cast<std::size_t>(std::numeric_limits<int>::max())));
                const int result = recv(socket, data + received, chunk, 0);
                if (result == SOCKET_ERROR || result == 0)
                {
                    error = result == 0
                        ? "The TCP peer closed the connection."
                        : "TCP receive failed with Winsock error "
                            + std::to_string(WSAGetLastError()) + ".";
                    return false;
                }
                received += static_cast<std::size_t>(result);
            }
            return true;
        }
    }

    TcpConnection::TcpConnection(SOCKET socket) noexcept : socket_(socket) {}

    TcpConnection::~TcpConnection()
    {
        Close();
    }

    TcpConnection::TcpConnection(TcpConnection&& other) noexcept
        : socket_(std::exchange(other.socket_, INVALID_SOCKET))
    {
    }

    TcpConnection& TcpConnection::operator=(TcpConnection&& other) noexcept
    {
        if (this != &other)
        {
            Close();
            socket_ = std::exchange(other.socket_, INVALID_SOCKET);
        }
        return *this;
    }

    bool TcpConnection::Connect(const std::string& host, std::uint16_t port,
        std::string& error)
    {
        Close();
        if (!EnsureWinsock(error))
            return false;

        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;

        addrinfo* addresses = nullptr;
        const std::string service = std::to_string(port);
        const int lookup = getaddrinfo(host.c_str(), service.c_str(), &hints, &addresses);
        if (lookup != 0)
        {
            error = "Could not resolve Host address (getaddrinfo: "
                + std::to_string(lookup) + ").";
            return false;
        }

        for (auto* address = addresses; address != nullptr; address = address->ai_next)
        {
            SOCKET candidate = socket(address->ai_family, address->ai_socktype,
                address->ai_protocol);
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

        freeaddrinfo(addresses);
        if (socket_ == INVALID_SOCKET)
        {
            error = "Could not connect to the Mosaic Host. Winsock error "
                + std::to_string(WSAGetLastError()) + ".";
            return false;
        }
        return true;
    }

    bool TcpConnection::SendPacket(const protocol::PacketHeader& header,
        std::span<const std::byte> payload, std::string& error) const
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = "Cannot send: TCP connection is closed.";
            return false;
        }
        if (payload.size() != header.payloadSize
            || payload.size() > protocol::kMaximumPayloadSize)
        {
            error = "Packet payload size does not match its header or exceeds the limit.";
            return false;
        }

        protocol::EncodedHeader encoded{};
        if (!protocol::EncodeHeader(header, encoded))
        {
            error = "Packet header is invalid.";
            return false;
        }

        return SendAll(socket_, reinterpret_cast<const char*>(encoded.data()),
                encoded.size(), error)
            && (payload.empty() || SendAll(socket_,
                reinterpret_cast<const char*>(payload.data()), payload.size(), error));
    }

    bool TcpConnection::ReceivePacket(protocol::PacketHeader& header,
        std::vector<std::byte>& payload, std::string& error) const
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = "Cannot receive: TCP connection is closed.";
            return false;
        }

        protocol::EncodedHeader encoded{};
        if (!ReceiveAll(socket_, reinterpret_cast<char*>(encoded.data()),
            encoded.size(), error))
            return false;

        protocol::PacketHeader decoded{};
        if (!protocol::DecodeHeader(encoded, decoded))
        {
            error = "Received an invalid or unsupported Mosaic packet header.";
            return false;
        }

        std::vector<std::byte> received(decoded.payloadSize);
        if (!received.empty() && !ReceiveAll(socket_,
            reinterpret_cast<char*>(received.data()), received.size(), error))
            return false;

        header = decoded;
        payload = std::move(received);
        return true;
    }

    bool TcpConnection::IsOpen() const noexcept
    {
        return socket_ != INVALID_SOCKET;
    }

    bool TcpConnection::WaitReadable(std::uint32_t timeoutMs) const noexcept
    {
        if (socket_ == INVALID_SOCKET) return false;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket_, &set);
        timeval timeout{ static_cast<long>(timeoutMs / 1000),
            static_cast<long>((timeoutMs % 1000) * 1000) };
        return select(0, &set, nullptr, nullptr, &timeout) > 0;
    }

    void TcpConnection::Close() noexcept
    {
        if (socket_ != INVALID_SOCKET)
        {
            shutdown(socket_, SD_BOTH);
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }

    TcpListener::~TcpListener()
    {
        Close();
    }

    bool TcpListener::Listen(std::uint16_t port, std::string& error)
    {
        Close();
        if (!EnsureWinsock(error))
            return false;

        socket_ = socket(AF_INET6, SOCK_STREAM, IPPROTO_TCP);
        if (socket_ == INVALID_SOCKET)
        {
            error = "Could not create TCP listener. Winsock error "
                + std::to_string(WSAGetLastError()) + ".";
            return false;
        }

        DWORD dualStack = 0;
        if (setsockopt(socket_, IPPROTO_IPV6, IPV6_V6ONLY,
            reinterpret_cast<const char*>(&dualStack), sizeof(dualStack)) == SOCKET_ERROR)
        {
            error = "Could not enable dual-stack TCP listening.";
            Close();
            return false;
        }

        sockaddr_in6 address{};
        address.sin6_family = AF_INET6;
        address.sin6_addr = in6addr_any;
        address.sin6_port = htons(port);

        if (bind(socket_, reinterpret_cast<const sockaddr*>(&address),
            sizeof(address)) == SOCKET_ERROR || listen(socket_, SOMAXCONN) == SOCKET_ERROR)
        {
            error = "Could not listen on TCP port " + std::to_string(port)
                + ". Winsock error " + std::to_string(WSAGetLastError()) + ".";
            Close();
            return false;
        }
        return true;
    }

    TcpConnection TcpListener::Accept(std::string& error) const
    {
        if (socket_ == INVALID_SOCKET)
        {
            error = "Cannot accept: TCP listener is closed.";
            return {};
        }

        const SOCKET accepted = accept(socket_, nullptr, nullptr);
        if (accepted == INVALID_SOCKET)
        {
            error = "TCP accept failed with Winsock error "
                + std::to_string(WSAGetLastError()) + ".";
            return {};
        }
        return TcpConnection(accepted);
    }

    bool TcpListener::IsOpen() const noexcept
    {
        return socket_ != INVALID_SOCKET;
    }

    bool TcpListener::WaitReadable(std::uint32_t timeoutMs) const noexcept
    {
        if (socket_ == INVALID_SOCKET) return false;
        fd_set set;
        FD_ZERO(&set);
        FD_SET(socket_, &set);
        timeval timeout{ static_cast<long>(timeoutMs / 1000),
            static_cast<long>((timeoutMs % 1000) * 1000) };
        return select(0, &set, nullptr, nullptr, &timeout) > 0;
    }

    std::uint16_t TcpListener::LocalPort() const noexcept
    {
        if (socket_ == INVALID_SOCKET)
            return 0;
        sockaddr_in6 address{};
        int length = sizeof(address);
        if (getsockname(socket_, reinterpret_cast<sockaddr*>(&address), &length) == SOCKET_ERROR)
            return 0;
        return ntohs(address.sin6_port);
    }

    void TcpListener::Close() noexcept
    {
        if (socket_ != INVALID_SOCKET)
        {
            shutdown(socket_, SD_BOTH);
            closesocket(socket_);
            socket_ = INVALID_SOCKET;
        }
    }
}
