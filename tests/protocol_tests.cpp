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
            std::cerr << "FAIL: " << description << '\\n';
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

    if (failures != 0)
    {
        std::cerr << failures << " protocol test(s) failed.\\n";
        return 1;
    }

    std::cout << "All Mosaic protocol tests passed.\\n";
    return 0;
}
