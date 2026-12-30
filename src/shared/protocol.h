#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace mosaic::protocol
{
    inline constexpr std::array<std::byte, 4> kWireMagic{
        std::byte{0x4D}, std::byte{0x4F}, std::byte{0x53}, std::byte{0x43}
    };
    inline constexpr std::uint16_t kProtocolVersion = 1;
    inline constexpr std::size_t kHeaderSize = 28;
    inline constexpr std::uint32_t kMaximumPayloadSize = 64u * 1024u * 1024u;

    enum class MessageType : std::uint16_t
    {
        Hello = 1,
        Welcome = 2,
        VideoFrame = 3,
        Ping = 4,
        Pong = 5,
        Goodbye = 6,
        Error = 7
    };

    // All integer fields are encoded as big-endian values. The timestamp is
    // monotonic in the sender's clock domain; it is not directly comparable
    // with a timestamp produced by another computer.
    struct PacketHeader
    {
        MessageType type = MessageType::Error;
        std::uint32_t payloadSize = 0;
        std::uint64_t sequence = 0;
        std::uint64_t timestamp100ns = 0;
    };

    using EncodedHeader = std::array<std::byte, kHeaderSize>;

    inline constexpr std::uint32_t kMaximumVideoDimension = 16384;
    inline constexpr std::uint16_t kMaximumFramesPerSecond = 240;
    inline constexpr std::uint16_t kCodecH264 = 0x0001;
    inline constexpr std::uint16_t kCodecHevc = 0x0002;
    inline constexpr std::uint16_t kKnownCodecMask = kCodecH264 | kCodecHevc;
    inline constexpr std::size_t kHelloPayloadSize = 28;
    inline constexpr std::size_t kWelcomePayloadSize = 20;
    inline constexpr std::size_t kVideoFramePrefixSize = 12;

    enum class VideoCodec : std::uint16_t
    {
        None = 0,
        H264 = 1,
        Hevc = 2
    };

    struct HelloPayload
    {
        std::array<std::byte, 16> deviceId{};
        std::uint32_t sourceWidth = 0;
        std::uint32_t sourceHeight = 0;
        std::uint16_t maximumFramesPerSecond = 0;
        std::uint16_t supportedCodecs = 0;
    };

    struct WelcomePayload
    {
        std::uint64_t streamId = 0;
        VideoCodec codec = VideoCodec::H264;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::uint16_t framesPerSecond = 0;
    };

    struct VideoFramePrefix
    {
        std::uint64_t streamId = 0;
        bool keyFrame = false;
    };

    using EncodedHelloPayload = std::array<std::byte, kHelloPayloadSize>;
    using EncodedWelcomePayload = std::array<std::byte, kWelcomePayloadSize>;
    using EncodedVideoFramePrefix = std::array<std::byte, kVideoFramePrefixSize>;

    [[nodiscard]] bool EncodeHelloPayload(
        const HelloPayload& payload, EncodedHelloPayload& encoded) noexcept;
    [[nodiscard]] bool DecodeHelloPayload(
        std::span<const std::byte> encoded, HelloPayload& payload) noexcept;

    [[nodiscard]] bool EncodeWelcomePayload(
        const WelcomePayload& payload, EncodedWelcomePayload& encoded) noexcept;
    [[nodiscard]] bool DecodeWelcomePayload(
        std::span<const std::byte> encoded, WelcomePayload& payload) noexcept;

    [[nodiscard]] bool EncodeVideoFramePrefix(
        const VideoFramePrefix& prefix, EncodedVideoFramePrefix& encoded) noexcept;
    [[nodiscard]] bool DecodeVideoFramePrefix(
        std::span<const std::byte> payload, VideoFramePrefix& prefix) noexcept;

    [[nodiscard]] bool EncodeHeader(
        const PacketHeader& header,
        EncodedHeader& encoded) noexcept;

    [[nodiscard]] bool DecodeHeader(
        std::span<const std::byte> encoded,
        PacketHeader& header) noexcept;
}
