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
        Error = 7,
        InputEvent = 8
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

    enum class VideoCodec : std::uint16_t
    {
        H264 = 1,
        Mjpeg = 2
    };

    // VideoFrame payloads begin with this 12-byte big-endian descriptor,
    // followed by non-empty encoded image data.
    inline constexpr std::size_t kVideoFramePrefixSize = 12;
    inline constexpr std::uint32_t kMaximumVideoDimension = 16384;

    struct VideoFrameDescriptor
    {
        VideoCodec codec = VideoCodec::H264;
        std::uint16_t flags = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };

    using EncodedVideoFramePrefix =
        std::array<std::byte, kVideoFramePrefixSize>;

    [[nodiscard]] bool EncodeVideoFramePrefix(
        const VideoFrameDescriptor& descriptor,
        EncodedVideoFramePrefix& encoded) noexcept;

    [[nodiscard]] bool DecodeVideoFramePrefix(
        std::span<const std::byte> encoded,
        VideoFrameDescriptor& descriptor) noexcept;

    // On success, encodedFrame refers to the bytes after the fixed metadata prefix.
    [[nodiscard]] bool DecodeVideoFramePayload(
        std::span<const std::byte> payload,
        VideoFrameDescriptor& descriptor,
        std::span<const std::byte>& encodedFrame) noexcept;

    // Host-to-Agent input event payload. Coordinates are normalised to 0..65535.
    // For Key, code is a Win32 virtual-key code; for MouseButton, code is
    // 1=left, 2=right, 3=middle. MouseWheel uses value as a signed wheel delta.
    inline constexpr std::size_t kInputEventSize = 16;
    enum class InputKind : std::uint8_t { MouseMove = 1, MouseButton = 2, MouseWheel = 3, Key = 4 };
    enum class InputAction : std::uint8_t { None = 0, Down = 1, Up = 2 };
    struct InputEvent
    {
        InputKind kind = InputKind::MouseMove;
        InputAction action = InputAction::None;
        std::uint16_t code = 0;
        std::uint16_t x = 0;
        std::uint16_t y = 0;
        std::int32_t value = 0;
    };
    using EncodedInputEvent = std::array<std::byte, kInputEventSize>;
    [[nodiscard]] bool EncodeInputEvent(const InputEvent& event, EncodedInputEvent& encoded) noexcept;
    [[nodiscard]] bool DecodeInputEvent(std::span<const std::byte> encoded, InputEvent& event) noexcept;

    [[nodiscard]] bool EncodeHeader(
        const PacketHeader& header,
        EncodedHeader& encoded) noexcept;

    [[nodiscard]] bool DecodeHeader(
        std::span<const std::byte> encoded,
        PacketHeader& header) noexcept;
}
