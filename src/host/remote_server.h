#pragma once

#include "tcp_channel.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

class RemoteServer final
{
public:
    RemoteServer() = default;
    ~RemoteServer();

    RemoteServer(const RemoteServer&) = delete;
    RemoteServer& operator=(const RemoteServer&) = delete;

    [[nodiscard]] bool Start(std::uint16_t port, std::wstring& error);
    void Stop() noexcept;
    [[nodiscard]] std::wstring Status() const;
    [[nodiscard]] std::uint16_t Port() const noexcept;

private:
    void Worker() noexcept;
    void HandleClient(mosaic::net::TcpSocket& client) noexcept;
    void SetStatus(std::wstring status);

    mosaic::net::TcpListener listener_;
    std::atomic<bool> stopping_{true};
    std::thread worker_;
    mutable std::mutex statusMutex_;
    std::wstring status_ = L"Network disabled";
    bool winsockStarted_ = false;
};
