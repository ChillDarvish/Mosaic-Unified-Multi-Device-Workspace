# Mosaic

**Unified Multi-Device Workspace**

Mosaic combines screens from independent computers into one configurable workspace on a single display. The first target is a Windows desktop connected to a TV, with a second Windows laptop sending its screen over the local network.

> **Project status:** early native prototype. The Host captures its selected display with Windows Graphics Capture and composites it with placeholder regions using Direct3D 11. An opt-in TCP control channel supports Agent Hello/Welcome and Ping/Pong. Agent desktop capture, video encoding, video transfer, and Host decoding are not implemented yet.

## First usable milestone

Mosaic should be able to:

1. Run as a borderless full-screen application on a selected display (such as the TV connected to the Host PC).
2. Receive a live screen stream from another computer on the same local network.
3. Place that stream and a local Host-screen source into separate, resizable regions.
4. Keep the composite stable for at least 10 minutes at the TV's selected output resolution.

The first usable version is view-only. Remote keyboard/mouse control, audio routing, automatic device discovery, saved profiles, and multiple remote sources are later milestones.

## Current prototype

The Host creates a Win32 window and Direct3D 11 device, captures the selected display through Windows Graphics Capture, and renders the captured desktop in the large region of an asymmetric layout. The other two regions are placeholders. The flip-model swap chain uses a one-frame presentation queue. Regions are defined by a validated, normalised layout model. The Host can optionally listen for the Agent's TCP handshake; it does not receive or display remote video yet.

Launch full-screen on the primary display by default:

~~~powershell
.\build\Debug\mosaic-host.exe
~~~

List connected displays:

~~~powershell
.\build\Debug\mosaic-host.exe --list-displays
~~~

The display list uses zero-based indices. Select a display for the full-screen canvas:

~~~powershell
.\build\Debug\mosaic-host.exe --fullscreen --display 1
~~~

Replace 1 with the index shown for your TV. If `--display` is omitted, Mosaic uses the primary display. Add `--windowed` to open a resizable preview instead. Press **Escape** to exit.

## Agent connection smoke test

The current Agent tests the TCP control channel only; it does not capture or send video.

On the Host PC, enable the listener explicitly:

~~~powershell
.\build\Release\mosaic-host.exe --display 1 --listen --port 47890
~~~

On the laptop, connect to the Host PC's private LAN address:

~~~powershell
.\build\Release\mosaic-agent.exe --host 192.168.10.10 --port 47890
~~~

Replace the example IP with the Host PC's actual private IPv4 address. The Agent should report a successful Hello/Welcome exchange and Ping/Pong round trip. It will also state that no video codec was negotiated because capture and encoding are not implemented.

**Security warning:** the listener is disabled by default, but when enabled it binds to all IPv4 interfaces and has no authentication or encryption. Use it only on a trusted private LAN, allow it through Windows Firewall only on private networks, do not configure port forwarding, and close Mosaic when finished.

## Initial architecture

- **Mosaic Host:** runs on the PC connected to the TV; owns the full-screen output, layout, decoding, and composition.
- **Mosaic Agent:** currently performs a TCP control-channel smoke test; remote capture and video encoding remain to be implemented.
- **Shared protocol:** defines versioned framing and Hello/Welcome/VideoFrame payload schemas.
- **Shared layout:** defines normalised region geometry and fit modes independently of the renderer.
- **Renderer:** composes local and remote source textures into configurable rectangles.

See [Architecture](docs/ARCHITECTURE.md), [Wire protocol](docs/PROTOCOL.md), [Roadmap](docs/ROADMAP.md), [Technical spikes](docs/TECHNICAL_SPIKES.md), and [Development setup](docs/DEV_SETUP.md).

## Platform and technology direction

The first implementation is Windows-first and native C++20, built with CMake and MSVC. The Host currently uses Direct3D 11 and Windows Graphics Capture. Desktop Duplication remains a benchmark candidate if capture cadence or latency proves inadequate. Media Foundation and FFmpeg remain candidates for H.264 encoding/decoding.

These are engineering decisions to validate, not claims that capture or streaming is already implemented. TCP is currently used only for control messages. The video transport and codec still require latency, quality, and stability tests on the actual desktop, laptop, and network.

## Build

Requirements:

- Windows 10 or later, x64.
- Visual Studio 2022 with the **Desktop development with C++** workload.
- CMake 3.24 or later.

Configure and build from a Developer PowerShell or a terminal where the Visual Studio C++ build tools are available:

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~

Run the resulting executable from the corresponding configuration directory. To list displays or use a selected display:

~~~powershell
.\build\Release\mosaic-host.exe --list-displays
.\build\Release\mosaic-host.exe --fullscreen --display 1
~~~

The repository includes a Windows GitHub Actions build workflow that compiles Debug and Release, runs the protocol/layout unit tests, and uploads both Host and Agent executables in `mosaic-binaries-Debug` and `mosaic-binaries-Release` artifacts. Download the latest successful Release artifact from the Actions tab without installing a compiler. A successful CI run is a compilation/test check; rendering and capture behaviour still need to be verified on the actual Host PC and TV.

## Repository layout

~~~text
src/
  host/       Win32 Host window and Direct3D renderer
  agent/      TCP Agent handshake executable; capture/encoding planned
  shared/     Protocol, layout model, and TCP transport
docs/
  decisions/  Architecture decision records
tests/        Protocol and layout unit tests
.github/
  workflows/ Windows build validation
~~~

## Development principles

- Build the smallest end-to-end vertical slice before adding features.
- Prefer GPU-resident frames; avoid unnecessary GPU-to-CPU readbacks.
- Keep capture, transport, decode, and composition behind interfaces so they can be benchmarked independently.
- Treat authenticated pairing and encrypted transport as requirements before any release beyond a trusted-LAN prototype.
- Measure end-to-end latency, dropped frames, CPU/GPU use, and memory. Do not optimise by intuition alone.

## Current non-goals

- Replacing the operating systems' window managers.
- Extending a desktop across computers as if they were physically attached monitors.
- Supporting macOS/Linux in the first release.
- Building a custom HDMI capture device or FPGA compositor.

## Licence

No licence has been selected yet. Do not assume the code is open-source until a licence is added.
