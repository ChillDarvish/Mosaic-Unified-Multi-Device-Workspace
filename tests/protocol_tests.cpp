#include "protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>

namespace
{
    int failures = 0;

    void Check(bool condition, const char* description)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << description << '\n';
            ++failures;
        }
    }
}

int main()
{
    using namespace mosaic::protocol;

    const PacketHeader original{
        MessageType::VideoFrame,
        1'234'567,
        0x0102030405060708ull,
        0x8877665544332211ull
    };

    EncodedHeader encoded{};
    Check(EncodeHeader(original, encoded), "encode a valid video frame header");
    Check(encoded[0] == std::byte{0x4D} && encoded[3] == std::byte{0x43},
        "write the MOSC wire magic");
    Check(encoded[4] == std::byte{0x00} && encoded[5] == std::byte{0x01},
        "write the protocol version in big-endian order");
    Check(encoded[12] == std::byte{0x01} && encoded[19] == std::byte{0x08},
        "write the sequence number in big-endian order");

    PacketHeader decoded{};
    Check(DecodeHeader(encoded, decoded), "decode an encoded header");
    Check(decoded.type == original.type, "preserve the message type");
    Check(decoded.payloadSize == original.payloadSize, "preserve the payload size");
    Check(decoded.sequence == original.sequence, "preserve the sequence number");
    Check(decoded.timestamp100ns == original.timestamp100ns, "preserve the timestamp");

    PacketHeader maximumPayload{
        MessageType::VideoFrame, kMaximumPayloadSize, 0, 0
    };
    Check(EncodeHeader(maximumPayload, encoded), "accept the maximum permitted payload");

    PacketHeader oversizedPayload{
        MessageType::VideoFrame, kMaximumPayloadSize + 1u, 0, 0
    };
    Check(!EncodeHeader(oversizedPayload, encoded), "reject payloads above the limit");

    PacketHeader unknownType{
        static_cast<MessageType>(99), 0, 0, 0
    };
    Check(!EncodeHeader(unknownType, encoded), "reject unknown message types");

    Check(EncodeHeader(original, encoded), "re-encode a valid header before malformed-input checks");

    auto malformed = encoded;
    malformed[0] = std::byte{0x00};
    Check(!DecodeHeader(malformed, decoded), "reject an invalid magic value");

    malformed = encoded;
    malformed[5] = std::byte{0x02};
    Check(!DecodeHeader(malformed, decoded), "reject an unsupported protocol version");

    malformed = encoded;
    malformed[7] = std::byte{0x63};
    Check(!DecodeHeader(malformed, decoded), "reject an unknown message type");

    malformed = encoded;
    malformed[8] = std::byte{0x04};
    malformed[9] = std::byte{0x00};
    malformed[10] = std::byte{0x00};
    malformed[11] = std::byte{0x01};
    Check(!DecodeHeader(malformed, decoded), "reject an oversized declared payload");

    Check(!DecodeHeader(
        std::span<const std::byte>(encoded.data(), kHeaderSize - 1), decoded),
        "reject a truncated header");

    HelloPayload hello{};
    hello.deviceId[0] = std::byte{0xA1};
    hello.sourceWidth = 1920;
    hello.sourceHeight = 1080;
    hello.maximumFramesPerSecond = 60;
    hello.supportedCodecs = kCodecH264 | kCodecHevc;

    EncodedHelloPayload helloBytes{};
    Check(EncodeHelloPayload(hello, helloBytes), "encode a valid Hello payload");
    HelloPayload decodedHello{};
    Check(DecodeHelloPayload(helloBytes, decodedHello), "decode a valid Hello payload");
    Check(decodedHello.deviceId == hello.deviceId, "preserve the device identity");
    Check(decodedHello.sourceWidth == hello.sourceWidth
        && decodedHello.sourceHeight == hello.sourceHeight,
        "preserve source dimensions");
    Check(decodedHello.supportedCodecs == hello.supportedCodecs,
        "preserve supported codec flags");

    HelloPayload noEncoder = hello;
    noEncoder.supportedCodecs = 0;
    Check(EncodeHelloPayload(noEncoder, helloBytes),
        "allow a Hello payload when no video encoder is currently available");
    Check(DecodeHelloPayload(helloBytes, decodedHello)
        && decodedHello.supportedCodecs == 0,
        "preserve an empty encoder capability set");

    auto invalidHelloBytes = helloBytes;
    invalidHelloBytes[16] = std::byte{0x00};
    invalidHelloBytes[17] = std::byte{0x00};
    invalidHelloBytes[18] = std::byte{0x00};
    invalidHelloBytes[19] = std::byte{0x00};
    Check(!DecodeHelloPayload(invalidHelloBytes, decodedHello),
        "reject Hello payloads with zero dimensions");
    Check(!DecodeHelloPayload(
        std::span<const std::byte>(helloBytes.data(), helloBytes.size() - 1), decodedHello),
        "reject truncated Hello payloads");

    WelcomePayload welcome{0x1020304050607080ull, VideoCodec::H264, 1920, 1080, 60};
    EncodedWelcomePayload welcomeBytes{};
    Check(EncodeWelcomePayload(welcome, welcomeBytes), "encode a valid Welcome payload");
    WelcomePayload decodedWelcome{};
    Check(DecodeWelcomePayload(welcomeBytes, decodedWelcome), "decode a valid Welcome payload");
    Check(decodedWelcome.streamId == welcome.streamId, "preserve the stream identifier");
    Check(decodedWelcome.codec == welcome.codec
        && decodedWelcome.width == welcome.width
        && decodedWelcome.height == welcome.height
        && decodedWelcome.framesPerSecond == welcome.framesPerSecond,
        "preserve negotiated stream parameters");

    WelcomePayload noCodecWelcome{welcome.streamId, VideoCodec::None, 0, 0, 0};
    EncodedWelcomePayload noCodecWelcomeBytes{};
    Check(EncodeWelcomePayload(noCodecWelcome, noCodecWelcomeBytes),
        "allow a successful handshake without negotiated video");
    WelcomePayload decodedNoCodecWelcome{};
    Check(DecodeWelcomePayload(noCodecWelcomeBytes, decodedNoCodecWelcome)
        && decodedNoCodecWelcome.codec == VideoCodec::None,
        "decode the no-video-codec negotiation result");

    auto invalidWelcomeBytes = welcomeBytes;
    invalidWelcomeBytes[8] = std::byte{0x00};
    invalidWelcomeBytes[9] = std::byte{0x63};
    Check(!DecodeWelcomePayload(invalidWelcomeBytes, decodedWelcome),
        "reject unsupported negotiated codecs");

    VideoFramePrefix framePrefix{welcome.streamId, true};
    EncodedVideoFramePrefix framePrefixBytes{};
    Check(EncodeVideoFramePrefix(framePrefix, framePrefixBytes),
        "encode a video frame prefix");
    std::array<std::byte, kVideoFramePrefixSize + 1> videoPayload{};
    for (std::size_t i = 0; i < framePrefixBytes.size(); ++i)
        videoPayload[i] = framePrefixBytes[i];
    videoPayload.back() = std::byte{0x65}; // Non-empty access-unit payload.
    VideoFramePrefix decodedPrefix{};
    Check(DecodeVideoFramePrefix(videoPayload, decodedPrefix),
        "decode video frame metadata");
    Check(decodedPrefix.streamId == framePrefix.streamId && decodedPrefix.keyFrame,
        "preserve video stream ID and key-frame flag");

    auto invalidVideoPayload = videoPayload;
    invalidVideoPayload[8] = std::byte{0x00};
    invalidVideoPayload[9] = std::byte{0x02};
    Check(!DecodeVideoFramePrefix(invalidVideoPayload, decodedPrefix),
        "reject unknown video frame flags");
    Check(!DecodeVideoFramePrefix(
        std::span<const std::byte>(videoPayload.data(), kVideoFramePrefixSize),
        decodedPrefix),
        "reject video frames without an access unit");

    if (failures != 0)
    {
        std::cerr << failures << " protocol test(s) failed.\n";
        return 1;
    }

    std::cout << "All Mosaic protocol tests passed.\n";
    return 0;
}
