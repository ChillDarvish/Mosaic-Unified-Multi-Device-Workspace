#pragma once

#include "transport.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>
#include "protocol.h"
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
    [[nodiscard]] bool GetLatestVideoFrame(std::vector<std::byte>& encodedFrame,
        mosaic::protocol::VideoFrameDescriptor& descriptor, std::uint64_t& generation) const;

private:
    void Run();

    mosaic::transport::TcpListener listener_;
    std::thread worker_;
    std::atomic<bool> stopping_{ false };
    std::atomic<bool> connected_{ false };
    std::uint16_t port_ = 0;
    mutable std::mutex frameMutex_;
    std::vector<std::byte> latestEncodedFrame_;
    mosaic::protocol::VideoFrameDescriptor latestDescriptor_{};
    std::uint64_t frameGeneration_ = 0;
};
