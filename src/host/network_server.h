#pragma once

#include "transport.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

class HostNetworkServer final
{
public:
    HostNetworkServer() = default;
    ~HostNetworkServer();

    HostNetworkServer(const HostNetworkServer&) = delete;
    HostNetworkServer& operator=(const HostNetworkServer&) = delete;

    [[nodiscard]] bool Start(std::uint16_t port, std::string& error);
    void Stop() noexcept;
    [[nodiscard]] bool IsConnected() const noexcept;
    [[nodiscard]] std::uint16_t Port() const noexcept;

private:
    void Run();

    mosaic::transport::TcpListener listener_;
    mutable std::mutex connectionMutex_;
    mosaic::transport::TcpConnection connection_;
    std::thread worker_;
    std::atomic<bool> stopping_{ false };
    std::atomic<bool> connected_{ false };
    std::uint16_t port_ = 0;
};
