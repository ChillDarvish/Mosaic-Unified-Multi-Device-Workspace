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

    VideoFrameDescriptor frame{VideoCodec::H264, 0x0001, 1920, 1080};
    EncodedVideoFramePrefix framePrefix{};
    Check(EncodeVideoFramePrefix(frame, framePrefix), "encode H.264 frame metadata");
    VideoFrameDescriptor decodedFrame{};
    Check(DecodeVideoFramePrefix(framePrefix, decodedFrame), "decode frame metadata");
    Check(decodedFrame.codec == frame.codec && decodedFrame.flags == frame.flags
        && decodedFrame.width == frame.width && decodedFrame.height == frame.height,
        "preserve frame codec, flags, and dimensions");

    const std::array<std::byte, kVideoFramePrefixSize + 3> completePayload{
        framePrefix[0], framePrefix[1], framePrefix[2], framePrefix[3],
        framePrefix[4], framePrefix[5], framePrefix[6], framePrefix[7],
        framePrefix[8], framePrefix[9], framePrefix[10], framePrefix[11],
        std::byte{0x11}, std::byte{0x22}, std::byte{0x33}
    };
    std::span<const std::byte> encodedFrame;
    Check(DecodeVideoFramePayload(completePayload, decodedFrame, encodedFrame),
        "decode a complete video payload");
    Check(encodedFrame.size() == 3 && encodedFrame[0] == std::byte{0x11}
        && encodedFrame[2] == std::byte{0x33},
        "expose only the encoded image bytes after the metadata prefix");

    Check(!DecodeVideoFramePayload(framePrefix, decodedFrame, encodedFrame),
        "reject a metadata-only video payload");

    auto malformedFrame = framePrefix;
    malformedFrame[1] = std::byte{0x7F};
    Check(!DecodeVideoFramePrefix(malformedFrame, decodedFrame), "reject unknown video codec");
    Check(!DecodeVideoFramePrefix(
        std::span<const std::byte>(framePrefix.data(), kVideoFramePrefixSize - 1),
        decodedFrame), "reject truncated video frame metadata");

    VideoFrameDescriptor invalidFrame{VideoCodec::H264, 0, 0, 1080};
    Check(!EncodeVideoFramePrefix(invalidFrame, framePrefix), "reject zero-width video frames");
    invalidFrame = {VideoCodec::Mjpeg, 0, 1920, kMaximumVideoDimension + 1};
    Check(!EncodeVideoFramePrefix(invalidFrame, framePrefix), "reject unreasonable video dimensions");

    InputEvent mouseMove{InputKind::MouseMove, InputAction::None, 0, 32768, 65535, 0};
    EncodedInputEvent inputBytes{};
    Check(EncodeInputEvent(mouseMove, inputBytes), "encode a normalised mouse-move event");
    InputEvent decodedInput{};
    Check(DecodeInputEvent(inputBytes, decodedInput), "decode a mouse-move event");
    Check(decodedInput.kind == mouseMove.kind && decodedInput.x == mouseMove.x
        && decodedInput.y == mouseMove.y, "preserve normalised pointer coordinates");
    InputEvent keyDown{InputKind::Key, InputAction::Down, 0x41, 0, 0, 0};
    Check(EncodeInputEvent(keyDown, inputBytes) && DecodeInputEvent(inputBytes, decodedInput)
        && decodedInput.code == 0x41 && decodedInput.action == InputAction::Down,
        "round-trip a virtual-key press");
    InputEvent invalidButton{InputKind::MouseButton, InputAction::Down, 9, 0, 0, 0};
    Check(!EncodeInputEvent(invalidButton, inputBytes), "reject unsupported mouse buttons");
    PacketHeader inputHeader{MessageType::InputEvent, static_cast<std::uint32_t>(kInputEventSize), 9, 0};
    Check(EncodeHeader(inputHeader, encoded), "accept the new InputEvent packet type");

    if (failures != 0)
    {
        std::cerr << failures << " protocol test(s) failed.\n";
        return 1;
    }

    std::cout << "All Mosaic protocol tests passed.\n";
    return 0;
}
