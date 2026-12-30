# Architecture

## Product model
Mosaic is a **software video compositor**, not a virtual multi-monitor driver. Each computer continues to run its own operating system and applications. Mosaic transports selected screens to one Host, then arranges those video sources on the Host's physical display.

The PC connected to the TV is the **Host**. The laptop is a **Remote Agent**. Composition stays on the TV-connected PC, so the TV does not need native PBP/PIP.

## Current implementation
- Win32 Host window with Direct3D 11 compositor.
- Host-side Windows Graphics Capture for the local desktop.
- Shared versioned, length-prefixed packet protocol and TCP transport.
- Host TCP listener, Agent Hello/Welcome handshake, and Ping/Pong heartbeat.
- Agent-side primary-display capture using Windows Graphics Capture and Direct3D 11.
- Agent-side GPU-to-CPU readback and Windows Imaging Component (WIC) software JPEG encoding.
- Agent transmits MJPEG VideoFrame packets over TCP, targeting approximately 10 FPS, with cursor capture enabled.
- Host validates incoming packets, retains the newest encoded frame, decodes JPEG with WIC, uploads pixels to a Direct3D texture, and renders the remote feed in the `remote-laptop` layout region.
- Debug and Release CI builds with protocol, layout, and transport tests.

This is the first end-to-end remote-video path. It is a functional prototype, not yet a low-latency or production-ready streaming system.

## Components

### Mosaic Host
- Enumerates displays and renders borderless full-screen output.
- Captures its local display with Windows Graphics Capture.
- Listens for one remote Agent on TCP port 47832.
- Validates the protocol handshake, packet sequence, VideoFrame descriptor, and supported MJPEG codec.
- Retains only the newest encoded remote frame, decodes it, and updates the Direct3D remote texture.
- Uses a picture-in-picture layout: Host desktop fills the canvas and the remote laptop occupies a large 16:9 upper-right region.
- Registers Ctrl+Alt+M as a global minimise/restore shortcut so the Host desktop remains accessible while Mosaic is full-screen.
- Offers opt-in remote input mode, toggled with F8 while the Host window is focused. Pointer events inside the laptop panel are normalised to the Agent display; keyboard events are forwarded while remote mode is active. The mode turns off when the Host loses focus.

### Mosaic Agent
- Creates a Direct3D 11 device and captures the primary display with Windows Graphics Capture.
- Reads back the latest captured texture to CPU memory and encodes it as JPEG using Windows Imaging Component.
- Sends VideoFrame packets over TCP, targeting approximately 10 FPS.
- Exchanges heartbeat packets with the Host.
- Receives validated remote mouse movement, mouse-button, wheel, and virtual-key events and injects them into Windows using `SetCursorPos`/`SendInput`.
- The current path performs synchronous GPU readback, software encoding, and TCP transmission in one loop. It is deliberately simple and may consume significant CPU, memory bandwidth, and LAN bandwidth at high resolutions.

### Shared protocol and transport
- 28-byte big-endian packet header with magic, protocol version, message type, payload size, sequence, and monotonic timestamp.
- Fixed 16-byte input-event payload with normalised pointer coordinates, event kind/action, virtual-key or button code, and wheel delta.
- VideoFrame payload prefix: codec identifier (H.264 or MJPEG), flags, width, and height, followed by encoded frame bytes.
- TCP transport sends complete framed packets and handles partial socket reads/writes.
- Current Hello/Welcome payloads are fixed handshake identifiers. Authentication and encryption are not implemented.

**Security boundary:** this prototype is for a trusted private LAN only. Do not expose its unauthenticated TCP listener to the public internet. Authenticated pairing and encrypted transport are required before general release.

## Remaining work
1. Measure actual end-to-end quality, latency, CPU use, and network throughput on the Host and Agent hardware.
2. Replace synchronous CPU readback/software MJPEG with a bounded asynchronous pipeline and hardware H.264 where supported.
3. Add display/window selection and robust reconnect/shutdown behaviour.
4. Add authenticated pairing and encrypted transport before use on untrusted networks.
5. Verify opt-in remote input on the actual two-PC setup; then add audio, multiple Agents, discovery, and saved layouts as separate milestones.

## Current scope
Included: one Host, one Agent, local Host capture, Agent primary-display capture, MJPEG encoding/transmission, Host JPEG decoding, remote texture upload, and compositing in the remote-laptop region.
Included but not yet hardware-verified: opt-in keyboard, mouse-button, pointer, and wheel forwarding to one Agent. Excluded: audio, internet relay/NAT traversal, multiple Agents, automatic discovery, and saved profiles.
