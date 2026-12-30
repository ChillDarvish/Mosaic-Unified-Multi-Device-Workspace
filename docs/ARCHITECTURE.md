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
- Agent-side primary-display capture using Windows Graphics Capture and Direct3D 11.
- Agent-side GPU readback and WIC software JPEG encoding.
- Agent transmits encoded MJPEG frames using the VideoFrame packet format at an approximately 10 FPS target.
- Host validates incoming VideoFrame metadata, payload presence, and monotonically increasing Agent packet sequence numbers; it reports ingress counters.
- Debug and Release CI builds with protocol, layout, and transport tests.

**Important current limitation:** the Host receives and validates the Agent's MJPEG packets but does not yet decode them or display them in the compositor. The remote compositor regions remain placeholders.

## Components

### Mosaic Host
- Enumerates displays and renders borderless full-screen output.
- Captures its local display with Windows Graphics Capture.
- Listens for one remote Agent on TCP port 47832.
- Validates the protocol handshake, packet sequence, and incoming VideoFrame descriptor.
- Reports periodic video-ingress counters when valid frame packets arrive.
- Does not yet decode or composite remote video.

### Mosaic Agent
- Creates a Direct3D 11 device and captures the primary display with Windows Graphics Capture.
- Reads back the newest captured texture to CPU memory and encodes it as JPEG using Windows Imaging Component.
- Sends VideoFrame packets over TCP, targeting approximately 10 FPS.
- Exchanges heartbeat packets with the Host.
- This CPU readback/software encoding path is a functional prototype, not the intended high-efficiency final pipeline.

### Shared protocol and transport
- 28-byte big-endian packet header with magic, protocol version, message type, payload size, sequence, and monotonic timestamp.
- VideoFrame payload prefix: codec identifier (H.264 or MJPEG), flags, width, and height, all validated before use. Encoded frame bytes follow the fixed 12-byte prefix.
- TCP transport sends complete framed packets and handles partial socket reads/writes.
- Current Hello/Welcome payloads are fixed handshake identifiers. Authentication and encryption are not implemented.

**Security boundary:** this prototype is for a trusted private LAN only. Do not expose its unauthenticated TCP listener to the public internet. Authenticated pairing and encrypted transport are required before general release.

## Remaining video pipeline
1. Decode incoming MJPEG on the Host into a Direct3D-compatible texture.
2. Composite the remote texture in the selected layout region, preserving aspect ratio.
3. Replace or supplement software MJPEG with hardware H.264 when the end-to-end pipeline is stable.
4. Move capture, encode, send, receive, and decode onto bounded latest-frame queues so slow network or encoding work cannot accumulate stale frames.

The current Agent path uses CPU readback and software JPEG encoding. It is intentionally simpler than the planned GPU-resident H.264 path and may use significant CPU and LAN bandwidth at high resolutions.

## First milestone scope
Included now: one Host, one Agent connection, local Host capture, Agent primary-display capture, MJPEG encoding/transmission, TCP heartbeat, and Host-side VideoFrame packet validation.
Next: Host-side JPEG decoding and display of the remote source.
Excluded: remote input, audio, internet relay/NAT traversal, multiple Agents, automatic discovery, and saved profiles.
