# Mosaic Wire Protocol

## Scope

The shared protocol is transport-independent. It defines the byte framing used by the Host and Agent; it does not depend on Win32, Direct3D, or a particular socket API.

Version 1 currently defines the fixed packet header and message identifiers. Payload schemas, transport, pairing, and encryption are not implemented yet.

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

The names establish message identifiers only. Their payload layouts must be specified before either endpoint sends them.

## Security boundary

This framing format provides no encryption, authentication, or replay protection. Do not expose a prototype receiver to the public internet. Before use beyond a trusted LAN, Mosaic needs authenticated device pairing, an authenticated encrypted channel, strict payload validation, connection limits, and a defined reconnect policy.

## Tests

`mosaic-protocol-tests` validates big-endian round-tripping, magic/version/type handling, truncated headers, and payload-size limits. Run it with:

~~~powershell
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~
