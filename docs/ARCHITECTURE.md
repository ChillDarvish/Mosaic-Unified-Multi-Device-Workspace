# Architecture

## Product model
Mosaic is a **software video compositor**, not a virtual multi-monitor driver. Each computer continues to run its own operating system and applications. Mosaic transports selected screens to one Host, then arranges those video sources on the Host's physical display.

The PC connected to the TV is the **Host**. The laptop is a **Remote Agent**. Composition stays on the TV-connected PC, so the TV does not need native PBP/PIP.

## Current implementation
- Win32 Host window with Direct3D 11 compositor.
- Host-side Windows Graphics Capture for the local desktop.
- Shared versioned, length-prefixed packet protocol.
- TCP transport with IPv4/IPv6 connection support.
- Host TCP listener and Agent Hello/Welcome handshake.
- Ping/Pong heartbeat to detect broken connections.
- Host-side validation of incoming VideoFrame metadata, payload presence, and monotonically increasing Agent packet sequence numbers.
- Debug and Release CI builds with protocol, layout, and transport tests.

The Agent executable still performs connectivity and heartbeat only: it does not capture, encode, or transmit video. The Host can now recognise and validate a future VideoFrame packet, but does not decode or render remote frames. The remote compositor regions remain placeholders.

## Components

### Mosaic Host
- Enumerates displays and renders borderless full-screen output.
- Captures its local display with Windows Graphics Capture.
- Listens for one remote Agent on TCP port 47832.
- Validates the protocol handshake, packet sequence, and incoming VideoFrame descriptor.
- Reports periodic video-ingress counters when valid frame packets arrive.
- Does not yet decode or composite remote video.

### Mosaic Agent
- Currently connects to a Host address and port.
- Sends a versioned Hello packet and validates the Welcome response.
- Exchanges heartbeat packets while connected.
- Next: display/window selection, Windows Graphics Capture, hardware H.264 encoding, and frame transmission.

### Shared protocol and transport
- 28-byte big-endian packet header with magic, protocol version, message type, payload size, sequence, and monotonic timestamp.
- Defined VideoFrame payload prefix: codec identifier (H.264 or MJPEG), flags, width, and height, all validated before use. Encoded frame bytes follow the fixed 12-byte prefix.
- TCP transport sends complete framed packets and handles partial socket reads/writes.
- Current Hello/Welcome payloads are fixed handshake identifiers. Authentication and encryption are not implemented.

**Security boundary:** this prototype is for a trusted private LAN only. Do not expose its unauthenticated TCP listener to the public internet. Authenticated pairing and encrypted transport are required before general release.

## Video pipeline target
1. Capture a frame from the Agent's selected display/window.
2. Encode using hardware H.264 where available.
3. Send encoded frames with the VideoFrame descriptor (codec and dimensions) and packet timestamp.
4. Decode on the Host into a Direct3D-compatible texture.
5. Composite the remote texture alongside the local Host source.

The preferred path keeps frames GPU-resident where possible, avoiding unnecessary system-memory copies.

## First milestone scope
Included now: one Host, one Agent connection, local Host capture, TCP handshake, heartbeat, and Host-side VideoFrame packet validation.
Next: Agent capture/encode/stream, Host decode, and display of the remote source.
Excluded: remote input, audio, internet relay/NAT traversal, multiple Agents, automatic discovery, and saved profiles.
