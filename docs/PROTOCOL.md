# Mosaic Wire Protocol

## Scope

The shared protocol is transport-independent. It defines the byte framing used by the Host and Agent; it does not depend on Win32, Direct3D, or a particular socket API.

Version 1 defines the fixed packet header, message identifiers, and initial Hello, Welcome, and VideoFrame payload schemas. An opt-in TCP control channel now carries Hello/Welcome and Ping/Pong messages. Video capture/encoding, video transport, authenticated pairing, and encryption are not implemented yet.

## Packet header

Every message begins with a 28-byte header. All multi-byte integers use big-endian byte order.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Magic bytes: ASCII `MOSC` |
| 4 | 2 | Protocol version (currently 1) |
| 6 | 2 | Message type |
| 8 | 4 | Payload size in bytes |
| 12 | 8 | Sequence number |
| 20 | 8 | Sender timestamp in 100-nanosecond units |

The maximum declared payload is 64 MiB. Receivers must reject unknown versions, unknown message types, truncated headers, and payload lengths above this limit before allocating payload storage.

The sender timestamp is monotonic only within the sender's own clock domain. It must not be subtracted from the receiver's local clock without first estimating clock offset. Sequence numbers are used to identify missing or reordered video packets.

## Message types

| Value | Type | Purpose |
|---:|---|---|
| 1 | `Hello` | Agent introduction and capabilities |
| 2 | `Welcome` | Host acceptance and negotiated stream parameters |
| 3 | `VideoFrame` | One encoded video access unit |
| 4 | `Ping` | Keepalive and clock-offset measurement |
| 5 | `Pong` | Reply to a ping |
| 6 | `Goodbye` | Graceful stream shutdown |
| 7 | `Error` | Protocol or stream error |

The current payload layouts are:

### `Hello` — 28 bytes

| Offset | Size | Field |
|---:|---:|---|
| 0 | 16 | Device identifier (opaque 128-bit value) |
| 16 | 4 | Source width in pixels |
| 20 | 4 | Source height in pixels |
| 24 | 2 | Maximum frames per second |
| 26 | 2 | Supported codec bitmask (H.264 = 1, HEVC = 2) |

The device identifier must not be all zeroes. Dimensions are limited to 1–16,384 pixels per axis; advertised frame rate is 1–240 FPS. The codec bitmask may be zero when the Agent has no implemented encoder. Unknown bits are rejected.

### `Welcome` — 20 bytes

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | Host-assigned stream identifier |
| 8 | 2 | Selected codec (H.264 = 1, HEVC = 2) |
| 10 | 4 | Negotiated width |
| 14 | 4 | Negotiated height |
| 18 | 2 | Negotiated frames per second |

Stream identifier must be non-zero. If the selected codec is `None = 0`, width, height, and frame rate must all be zero. Otherwise dimensions and frame-rate limits match the Hello constraints.

### `VideoFrame` — 12-byte prefix followed by encoded access unit

| Offset | Size | Field |
|---:|---:|---|
| 0 | 8 | Stream identifier |
| 8 | 2 | Flags (bit 0 = key frame; all other bits reserved) |
| 10 | 2 | Reserved; must be zero |
| 12 | variable | Encoded H.264 or HEVC access unit |

A VideoFrame must contain at least one byte after its metadata prefix. Sequence number and sender timestamp come from the common packet header. The timestamp remains in the sender's clock domain.

These schemas establish framing and control-channel negotiation only. The current Agent advertises an empty codec set, so the Host returns `VideoCodec::None`; no video stream is started.

## Security boundary

This framing format provides no encryption, authentication, or replay protection. Do not expose a prototype receiver to the public internet. Before use beyond a trusted LAN, Mosaic needs authenticated device pairing, an authenticated encrypted channel, strict payload validation, connection limits, and a defined reconnect policy.

## Tests

`mosaic-protocol-tests` validates big-endian round-tripping, packet header rejection cases, Hello/Welcome negotiation payloads, and VideoFrame metadata. Run it with:

~~~powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~
