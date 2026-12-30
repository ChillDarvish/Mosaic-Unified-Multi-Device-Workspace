#include "protocol.h"

namespace mosaic::protocol
{
    namespace
    {
        bool IsKnownMessageType(std::uint16_t value) noexcept
        {
            return value >= static_cast<std::uint16_t>(MessageType::Hello)
                && value <= static_cast<std::uint16_t>(MessageType::InputEvent);
        }

        void WriteU16(EncodedHeader& output, std::size_t offset,
            std::uint16_t value) noexcept
        {
            output[offset] = std::byte{static_cast<unsigned char>((value >> 8) & 0xFF)};
            output[offset + 1] = std::byte{static_cast<unsigned char>(value & 0xFF)};
        }

        void WriteU32(EncodedHeader& output, std::size_t offset,
            std::uint32_t value) noexcept
        {
            for (std::size_t index = 0; index < 4; ++index)
            {
                const auto shift = static_cast<unsigned int>((3 - index) * 8);
                output[offset + index] = std::byte{
                    static_cast<unsigned char>((value >> shift) & 0xFF)
                };
            }
        }

        void WriteU64(EncodedHeader& output, std::size_t offset,
            std::uint64_t value) noexcept
        {
            for (std::size_t index = 0; index < 8; ++index)
            {
                const auto shift = static_cast<unsigned int>((7 - index) * 8);
                output[offset + index] = std::byte{
                    static_cast<unsigned char>((value >> shift) & 0xFF)
                };
            }
        }

        std::uint16_t ReadU16(std::span<const std::byte> input,
            std::size_t offset) noexcept
        {
            return static_cast<std::uint16_t>(
                (std::to_integer<std::uint16_t>(input[offset]) << 8)
                | std::to_integer<std::uint16_t>(input[offset + 1]));
        }

        std::uint32_t ReadU32(std::span<const std::byte> input,
            std::size_t offset) noexcept
        {
            std::uint32_t value = 0;
            for (std::size_t index = 0; index < 4; ++index)
            {
                value = (value << 8) | std::to_integer<std::uint32_t>(input[offset + index]);
            }
            return value;
        }

        std::uint64_t ReadU64(std::span<const std::byte> input,
            std::size_t offset) noexcept
        {
            std::uint64_t value = 0;
            for (std::size_t index = 0; index < 8; ++index)
            {
                value = (value << 8) | std::to_integer<std::uint64_t>(input[offset + index]);
            }
            return value;
        }
    }

    bool EncodeVideoFramePrefix(
        const VideoFrameDescriptor& descriptor,
        EncodedVideoFramePrefix& encoded) noexcept
    {
        const auto codec = static_cast<std::uint16_t>(descriptor.codec);
        if ((codec != static_cast<std::uint16_t>(VideoCodec::H264)
                && codec != static_cast<std::uint16_t>(VideoCodec::Mjpeg))
            || descriptor.width == 0 || descriptor.height == 0
            || descriptor.width > kMaximumVideoDimension
            || descriptor.height > kMaximumVideoDimension)
            return false;

        encoded[0] = std::byte{static_cast<unsigned char>(codec >> 8)};
        encoded[1] = std::byte{static_cast<unsigned char>(codec & 0xFF)};
        encoded[2] = std::byte{static_cast<unsigned char>(descriptor.flags >> 8)};
        encoded[3] = std::byte{static_cast<unsigned char>(descriptor.flags & 0xFF)};
        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto shift = static_cast<unsigned int>((3 - i) * 8);
            encoded[4 + i] = std::byte{static_cast<unsigned char>((descriptor.width >> shift) & 0xFF)};
            encoded[8 + i] = std::byte{static_cast<unsigned char>((descriptor.height >> shift) & 0xFF)};
        }
        return true;
    }

    bool DecodeVideoFramePrefix(
        std::span<const std::byte> encoded,
        VideoFrameDescriptor& descriptor) noexcept
    {
        if (encoded.size() < kVideoFramePrefixSize)
            return false;

        const auto codec = ReadU16(encoded, 0);
        const auto width = ReadU32(encoded, 4);
        const auto height = ReadU32(encoded, 8);
        if ((codec != static_cast<std::uint16_t>(VideoCodec::H264)
                && codec != static_cast<std::uint16_t>(VideoCodec::Mjpeg))
            || width == 0 || height == 0
            || width > kMaximumVideoDimension || height > kMaximumVideoDimension)
            return false;

        descriptor.codec = static_cast<VideoCodec>(codec);
        descriptor.flags = ReadU16(encoded, 2);
        descriptor.width = width;
        descriptor.height = height;
        return true;
    }

    bool DecodeVideoFramePayload(
        std::span<const std::byte> payload,
        VideoFrameDescriptor& descriptor,
        std::span<const std::byte>& encodedFrame) noexcept
    {
        if (payload.size() <= kVideoFramePrefixSize)
            return false;

        VideoFrameDescriptor decoded{};
        if (!DecodeVideoFramePrefix(payload.first(kVideoFramePrefixSize), decoded))
            return false;

        descriptor = decoded;
        encodedFrame = payload.subspan(kVideoFramePrefixSize);
        return true;
    }

    bool EncodeInputEvent(const InputEvent& event, EncodedInputEvent& encoded) noexcept
    {
        const auto kind = static_cast<std::uint8_t>(event.kind);
        const auto action = static_cast<std::uint8_t>(event.action);
        if (kind < 1 || kind > 4 || action > 2) return false;
        if (event.kind == InputKind::MouseMove && event.action != InputAction::None) return false;
        if (event.kind == InputKind::MouseButton
            && (event.action == InputAction::None || event.code < 1 || event.code > 3)) return false;
        if (event.kind == InputKind::MouseWheel
            && (event.action != InputAction::None || event.value == 0)) return false;
        if (event.kind == InputKind::Key
            && (event.action == InputAction::None || event.code == 0)) return false;
        encoded[0] = std::byte{kind}; encoded[1] = std::byte{action};
        encoded[2] = std::byte{static_cast<unsigned char>(event.code >> 8)};
        encoded[3] = std::byte{static_cast<unsigned char>(event.code & 0xFF)};
        encoded[4] = std::byte{static_cast<unsigned char>(event.x >> 8)};
        encoded[5] = std::byte{static_cast<unsigned char>(event.x & 0xFF)};
        encoded[6] = std::byte{static_cast<unsigned char>(event.y >> 8)};
        encoded[7] = std::byte{static_cast<unsigned char>(event.y & 0xFF)};
        const auto rawValue = static_cast<std::uint32_t>(event.value);
        for (std::size_t i = 0; i < 4; ++i)
            encoded[8 + i] = std::byte{static_cast<unsigned char>((rawValue >> ((3 - i) * 8)) & 0xFF)};
        for (std::size_t i = 12; i < kInputEventSize; ++i) encoded[i] = std::byte{0};
        return true;
    }

    bool DecodeInputEvent(std::span<const std::byte> encoded, InputEvent& event) noexcept
    {
        if (encoded.size() != kInputEventSize || encoded[12] != std::byte{0}
            || encoded[13] != std::byte{0} || encoded[14] != std::byte{0}
            || encoded[15] != std::byte{0}) return false;
        InputEvent decoded{};
        decoded.kind = static_cast<InputKind>(std::to_integer<std::uint8_t>(encoded[0]));
        decoded.action = static_cast<InputAction>(std::to_integer<std::uint8_t>(encoded[1]));
        decoded.code = ReadU16(encoded, 2); decoded.x = ReadU16(encoded, 4); decoded.y = ReadU16(encoded, 6);
        decoded.value = static_cast<std::int32_t>(ReadU32(encoded, 8));
        EncodedInputEvent validated{};
        if (!EncodeInputEvent(decoded, validated)) return false;
        event = decoded;
        return true;
    }

    bool EncodeHeader(const PacketHeader& header, EncodedHeader& encoded) noexcept
    {
        const auto type = static_cast<std::uint16_t>(header.type);
        if (!IsKnownMessageType(type) || header.payloadSize > kMaximumPayloadSize)
            return false;

        encoded[0] = kWireMagic[0];
        encoded[1] = kWireMagic[1];
        encoded[2] = kWireMagic[2];
        encoded[3] = kWireMagic[3];
        WriteU16(encoded, 4, kProtocolVersion);
        WriteU16(encoded, 6, type);
        WriteU32(encoded, 8, header.payloadSize);
        WriteU64(encoded, 12, header.sequence);
        WriteU64(encoded, 20, header.timestamp100ns);
        return true;
    }

    bool DecodeHeader(std::span<const std::byte> encoded, PacketHeader& header) noexcept
    {
        if (encoded.size() < kHeaderSize)
            return false;

        for (std::size_t index = 0; index < kWireMagic.size(); ++index)
        {
            if (encoded[index] != kWireMagic[index])
                return false;
        }

        if (ReadU16(encoded, 4) != kProtocolVersion)
            return false;

        const auto type = ReadU16(encoded, 6);
        const auto payloadSize = ReadU32(encoded, 8);
        if (!IsKnownMessageType(type) || payloadSize > kMaximumPayloadSize)
            return false;

        PacketHeader decoded;
        decoded.type = static_cast<MessageType>(type);
        decoded.payloadSize = payloadSize;
        decoded.sequence = ReadU64(encoded, 12);
        decoded.timestamp100ns = ReadU64(encoded, 20);
        header = decoded;
        return true;
    }
}
