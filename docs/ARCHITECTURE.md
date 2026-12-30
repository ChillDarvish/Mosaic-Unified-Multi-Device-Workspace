# Architecture

## Product model

Mosaic is a **software video compositor**, not a virtual multi-monitor driver. Each computer continues to run its own operating system and applications. Mosaic transports selected screens to one Host, then arranges those video sources on the Host's physical display.

The PC connected to the TV is the **Host**. The laptop is a **Remote Agent**. Keeping composition on the TV-connected PC means the final image is produced locally and the TV needs no native PBP/PIP feature.

## System overview

~~~text
REMOTE LAPTOP                                      HOST PC (connected to TV)
+-----------------------+                         +----------------------------+
| Mosaic Agent          |                         | Mosaic Host                |
|                       |                         |                            |
| Capture selected      |   compressed video      | Receive / jitter buffer    |
| display or window     |  -------------------->  | Decode to GPU texture      |
| Encode video          |   local network          |                            |
+-----------------------+                         | Local screen capture      |
                                                  | (self-window excluded)    |
                                                  |             |              |
                                                  |             v              |
                                                  | Layout engine             |
                                                  |             |              |
                                                  | Direct3D compositor       |
                                                  +-------------|--------------+
                                                                |
                                                                v
                                                        TV / selected display
~~~

## Components

### Mosaic Host

Responsibilities:

- Enumerate displays and let the user choose the TV output.
- Run a borderless full-screen output window on that display.
- Accept remote-agent pairing and stream connections.
- Receive/decode remote video.
- Capture the Host's selected display or application as a local source.
- Apply layouts and compose all active sources into one output surface.
- Expose basic controls for connect, disconnect, layout selection, and exit.

### Mosaic Agent

The current `mosaic-agent.exe` is a protocol smoke test. It connects to the Host, sends a Hello with its device ID and display dimensions, receives Welcome, measures one Ping/Pong round trip, then sends Goodbye. It advertises no codec because encoding is not implemented.

Eventual responsibilities:

- Let the user select a display or application window to share.
- Capture frames without blocking the UI.
- Encode frames using a hardware encoder when available, with a software fallback.
- Send stream metadata and encoded frames to the Host.
- Report resolution, frame rate, and connection state.

### Shared protocol

The protocol should describe:

- Protocol version and device identity.
- Pairing/authentication state.
- Stream ID, dimensions, frame rate, codec, and timestamps.
- Connection health and capability negotiation.
- Future input-routing and audio messages (not implemented in the first milestone).

Keep the protocol independent of the UI and renderer. The implementation now has a versioned packet header, Hello/Welcome/VideoFrame payload schemas, and an opt-in TCP control channel. The Agent can connect, negotiate a no-codec session, exchange Ping/Pong, and disconnect. Video payload transfer/decoding, authenticated pairing, and encryption remain unimplemented. The listener binds to all IPv4 interfaces and has no authentication; it must stay disabled unless explicitly used on a trusted private LAN. Never expose it through port forwarding.

## Capture and rendering

The current Host opens a Win32 window, creates a Direct3D 11 device, captures the selected monitor with Windows Graphics Capture, and samples the newest captured frame as a GPU texture in the compositor. The two remote regions remain placeholders. With `--listen`, the Host accepts a TCP Agent connection and performs Hello/Welcome plus Ping/Pong; the Agent currently sends no video.

The preferred eventual frame path is GPU-resident where possible:

1. Capture a frame from a display/window.
2. Encode remote frames without copying through system memory unless required.
3. Decode received frames into a texture usable by the renderer.
4. Sample each source texture in the compositor.
5. Draw it into the rectangle specified by the active layout.

Windows Graphics Capture provides display/window capture APIs and Direct3D-backed frame pools. Desktop Duplication is also worth testing for full-display capture because the local Host must capture its own desktop while Mosaic is visible. The Host's own output window must not appear recursively in the local source. Test `WDA_EXCLUDEFROMCAPTURE` on the actual Windows 10 Host; do not assume it behaves identically across every capture path or GPU driver.

## Layout model

A layout is a validated list of source placements, defined in `src/shared/layout.h` independently of the renderer. Each placement contains:

- `source_id`
- `x`, `y`, `width`, `height` as normalised values from 0.0 to 1.0
- `fit_mode` (`contain` or `stretch` in the current implementation)
- `z_order`
- `region_id` to identify the placement separately from its source
- optional `rotation` and `muted` fields are future extensions, not implemented yet

Normalised coordinates make layouts independent of the TV's exact resolution. The renderer sorts regions by z-order, converts normalised bounds to output pixels, and applies the requested fit mode. The initial built-in layout is asymmetric; runtime editing and layout serialisation are not implemented yet.

## First milestone scope

Included:

- One Host on the desktop PC.
- One Agent on the laptop.
- One remote video stream over the same LAN.
- One local Host screen source.
- Two independent regions in a full-screen composite.
- Basic layout editing or a small set of hard-coded test layouts initially.
- Connection status and clear failure messages.

Excluded:

- Remote mouse/keyboard control.
- Audio capture, routing, and mixing.
- Internet relay or NAT traversal.
- Multiple remote Agents.
- Automatic device discovery.
- Saved profiles and startup automation.

## Quality targets to measure

The first prototype should record, rather than merely display:

- Capture frame rate and dropped frames.
- Encode/decode time.
- Network round-trip and stream delay.
- End-to-end glass-to-glass latency.
- Host CPU, GPU, and memory use.
- Behaviour after resolution changes, disconnects, and sleep/wake.

A provisional target is a stable 30 FPS remote source on the LAN. A 60 FPS target should be attempted after the full pipeline works. Latency thresholds should be set after measuring the real Wi-Fi/Ethernet path.
