#include "protocol.h"

namespace mosaic::protocol
{
    namespace
    {
        bool IsKnownMessageType(std::uint16_t value) noexcept
        {
            return value >= static_cast<std::uint16_t>(MessageType::Hello)
                && value <= static_cast<std::uint16_t>(MessageType::Error);
        }

        template <std::size_t Size>
        void WriteU16(std::array<std::byte, Size>& output, std::size_t offset,
            std::uint16_t value) noexcept
        {
            output[offset] = std::byte{static_cast<unsigned char>((value >> 8) & 0xFF)};
            output[offset + 1] = std::byte{static_cast<unsigned char>(value & 0xFF)};
        }

        template <std::size_t Size>
        void WriteU32(std::array<std::byte, Size>& output, std::size_t offset,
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

        template <std::size_t Size>
        void WriteU64(std::array<std::byte, Size>& output, std::size_t offset,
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


    bool EncodeHelloPayload(const HelloPayload& payload, EncodedHelloPayload& encoded) noexcept
    {
        bool hasDeviceId = false;
        for (const auto byte : payload.deviceId)
            hasDeviceId = hasDeviceId || byte != std::byte{0};

        if (!hasDeviceId || payload.sourceWidth == 0
            || payload.sourceHeight == 0
            || payload.sourceWidth > kMaximumVideoDimension
            || payload.sourceHeight > kMaximumVideoDimension
            || payload.maximumFramesPerSecond == 0
            || payload.maximumFramesPerSecond > kMaximumFramesPerSecond
            || (payload.supportedCodecs & ~kKnownCodecMask) != 0)
        {
            return false;
        }

        for (std::size_t index = 0; index < payload.deviceId.size(); ++index)
            encoded[index] = payload.deviceId[index];

        WriteU32(encoded, 16, payload.sourceWidth);
        WriteU32(encoded, 20, payload.sourceHeight);
        WriteU16(encoded, 24, payload.maximumFramesPerSecond);
        WriteU16(encoded, 26, payload.supportedCodecs);
        return true;
    }

    bool DecodeHelloPayload(std::span<const std::byte> encoded, HelloPayload& payload) noexcept
    {
        if (encoded.size() != kHelloPayloadSize)
            return false;

        HelloPayload decoded;
        bool hasDeviceId = false;
        for (std::size_t index = 0; index < decoded.deviceId.size(); ++index)
        {
            decoded.deviceId[index] = encoded[index];
            hasDeviceId = hasDeviceId || encoded[index] != std::byte{0};
        }

        decoded.sourceWidth = ReadU32(encoded, 16);
        decoded.sourceHeight = ReadU32(encoded, 20);
        decoded.maximumFramesPerSecond = ReadU16(encoded, 24);
        decoded.supportedCodecs = ReadU16(encoded, 26);

        if (!hasDeviceId || decoded.sourceWidth == 0
            || decoded.sourceHeight == 0
            || decoded.sourceWidth > kMaximumVideoDimension
            || decoded.sourceHeight > kMaximumVideoDimension
            || decoded.maximumFramesPerSecond == 0
            || decoded.maximumFramesPerSecond > kMaximumFramesPerSecond
            || (decoded.supportedCodecs & ~kKnownCodecMask) != 0)
        {
            return false;
        }

        payload = decoded;
        return true;
    }

    bool EncodeWelcomePayload(
        const WelcomePayload& payload, EncodedWelcomePayload& encoded) noexcept
    {
        const auto codec = static_cast<std::uint16_t>(payload.codec);
        const bool noCodecSelected = payload.codec == VideoCodec::None;
        if (payload.streamId == 0
            || (codec != static_cast<std::uint16_t>(VideoCodec::None)
                && codec != static_cast<std::uint16_t>(VideoCodec::H264)
                && codec != static_cast<std::uint16_t>(VideoCodec::Hevc))
            || (noCodecSelected
                && (payload.width != 0 || payload.height != 0
                    || payload.framesPerSecond != 0))
            || (!noCodecSelected
                && (payload.width == 0 || payload.height == 0
                    || payload.width > kMaximumVideoDimension
                    || payload.height > kMaximumVideoDimension
                    || payload.framesPerSecond == 0
                    || payload.framesPerSecond > kMaximumFramesPerSecond)))
        {
            return false;
        }

        WriteU64(encoded, 0, payload.streamId);
        WriteU16(encoded, 8, codec);
        WriteU32(encoded, 10, payload.width);
        WriteU32(encoded, 14, payload.height);
        WriteU16(encoded, 18, payload.framesPerSecond);
        return true;
    }

    bool DecodeWelcomePayload(
        std::span<const std::byte> encoded, WelcomePayload& payload) noexcept
    {
        if (encoded.size() != kWelcomePayloadSize)
            return false;

        WelcomePayload decoded;
        decoded.streamId = ReadU64(encoded, 0);
        decoded.codec = static_cast<VideoCodec>(ReadU16(encoded, 8));
        decoded.width = ReadU32(encoded, 10);
        decoded.height = ReadU32(encoded, 14);
        decoded.framesPerSecond = ReadU16(encoded, 18);

        const auto codec = static_cast<std::uint16_t>(decoded.codec);
        const bool noCodecSelected = decoded.codec == VideoCodec::None;
        if (decoded.streamId == 0
            || (codec != static_cast<std::uint16_t>(VideoCodec::None)
                && codec != static_cast<std::uint16_t>(VideoCodec::H264)
                && codec != static_cast<std::uint16_t>(VideoCodec::Hevc))
            || (noCodecSelected
                && (decoded.width != 0 || decoded.height != 0
                    || decoded.framesPerSecond != 0))
            || (!noCodecSelected
                && (decoded.width == 0 || decoded.height == 0
                    || decoded.width > kMaximumVideoDimension
                    || decoded.height > kMaximumVideoDimension
                    || decoded.framesPerSecond == 0
                    || decoded.framesPerSecond > kMaximumFramesPerSecond)))
        {
            return false;
        }

        payload = decoded;
        return true;
    }

    bool EncodeVideoFramePrefix(
        const VideoFramePrefix& prefix, EncodedVideoFramePrefix& encoded) noexcept
    {
        if (prefix.streamId == 0)
            return false;

        WriteU64(encoded, 0, prefix.streamId);
        WriteU16(encoded, 8, prefix.keyFrame ? 0x0001 : 0x0000);
        WriteU16(encoded, 10, 0);
        return true;
    }

    bool DecodeVideoFramePrefix(
        std::span<const std::byte> payload, VideoFramePrefix& prefix) noexcept
    {
        if (payload.size() <= kVideoFramePrefixSize
            || payload.size() > kMaximumPayloadSize)
        {
            return false;
        }

        const auto streamId = ReadU64(payload, 0);
        const auto flags = ReadU16(payload, 8);
        const auto reserved = ReadU16(payload, 10);
        if (streamId == 0 || (flags & ~0x0001u) != 0 || reserved != 0)
            return false;

        VideoFramePrefix decoded;
        decoded.streamId = streamId;
        decoded.keyFrame = (flags & 0x0001u) != 0;
        prefix = decoded;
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
