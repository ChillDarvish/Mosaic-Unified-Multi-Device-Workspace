# Technical spikes

These are short experiments to settle risky choices before building product features.

## S1 — Host output and compositor

**Initial implementation exists.** The Win32 + Direct3D 11 Host creates a device and swap chain, opens a window, and draws three test rectangles. Validate it on the actual Host PC and TV, then extend it to:

- enumerate attached displays;
- let the user select the target display;
- survive display resolution changes;
- expose layout rectangles as data rather than hard-coded draw calls.

## S2 — Windows Graphics Capture probe

**Initial implementation exists.** The Host now starts a Windows Graphics Capture session for the selected monitor using the Host's existing D3D11 device. It counts acquired frames and reports the captured dimensions in the window title.

The Host sets `WDA_EXCLUDEFROMCAPTURE` on its output window before starting the capture session. This is intended to prevent recursive capture, but it must be verified on the actual Windows 10 Host and GPU driver. A successful CI build does not prove that the API works at runtime.

Next checks:

- Confirm the frame counter advances on the Host PC.
- Confirm the reported dimensions match the selected monitor.
- Inspect the captured frame content in the next renderer integration step.
- Verify the Mosaic output window is absent from captured content.
- Compare Desktop Duplication only if WGC proves unsuitable or too costly.

## S3 — Video pipeline and codec

Test one remote 1080p stream at 30 FPS first (only if both devices and the TV output support it). Compare:

- Intel hardware H.264 encoding on the laptop;
- software H.264 encoding as a fallback;
- NVIDIA hardware decoding on the Host;
- software decoding as a fallback.

Measure encode time, decode time, end-to-end delay, GPU/CPU load, frame drops, and image quality. Avoid CPU readback of GPU frames unless the first prototype requires it.

## S4 — Transport

Compare a simple local-LAN UDP/RTP prototype with a WebRTC-based option. The decision must account for latency, packet-loss behaviour, reconnects, authentication, encryption, and implementation complexity.

Do not expose a raw prototype stream port to the internet. Add authenticated pairing and encryption before any wider release.

## S5 — Layout schema

Use normalised rectangle coordinates so a layout can be reused at different output resolutions. Validate that layouts cannot create invalid rectangles, negative dimensions, or off-screen geometry.
