# Mosaic

**Unified Multi-Device Workspace**

Mosaic combines screens from independent computers into one configurable workspace on a single display. The first target is a Windows desktop connected to a TV, with a second Windows laptop sending its screen over the local network.

> **Project status:** end-to-end remote MJPEG prototype. The Host captures its local display, receives an Agent's primary-display stream over TCP, decodes JPEG frames, and composites the remote feed into the `remote-laptop` layout region. This is an early prototype, not a production-ready low-latency streaming system.

## Current capabilities

- Full-screen or windowed Host output on a selected display.
- Local Host display capture using Windows Graphics Capture.
- Remote Agent primary-display capture using Windows Graphics Capture, including the Agent's visible cursor.
- WIC software JPEG encoding on the Agent and MJPEG frame transport over TCP.
- WIC JPEG decoding and Direct3D texture upload on the Host.
- Default picture-in-picture layout: Host desktop fills the canvas; laptop occupies a large 16:9 panel in the upper-right.
- One Agent connection at a time; target rate is approximately 10 frames per second.

The current video path uses GPU-to-CPU readback and synchronous software JPEG encoding. CPU use, image quality, bandwidth, and end-to-end latency must be tested on the actual machines and network. Hardware H.264 and a bounded asynchronous pipeline are planned improvements.

The current version displays the remote cursor but does not forward mouse or keyboard input to the laptop. Remote input control, audio routing, automatic device discovery, saved profiles, and multiple remote sources are later milestones.

## Run Mosaic

### 1. Start the Host on the PC connected to the TV

Allow `mosaic-host.exe` through Windows Firewall on your **private network** for TCP port **47832**. Then launch:

~~~powershell
.\build\Release\mosaic-host.exe
~~~

The Host listens for one Agent on TCP 47832. It uses the primary display by default. To list displays or select the TV:

~~~powershell
.\build\Release\mosaic-host.exe --list-displays
.\build\Release\mosaic-host.exe --fullscreen --display 1
~~~

Replace `1` with the TV's zero-based display index. Add `--windowed` for a resizable preview. Press **F8** to toggle remote-control mode (keyboard input is sent to the laptop while active; mouse input is sent when the pointer is over the laptop panel). Press F8 again to return to local control. **Ctrl+Alt+M** minimises/restores Mosaic to access the Host desktop; **Escape** exits.

### 2. Start the Agent on the laptop

Find the Host PC's LAN IPv4 address, then run the Agent on the laptop:

~~~powershell
.\build\Release\mosaic-agent.exe 192.168.1.20
~~~

Replace the example address with the Host PC's actual LAN address. The optional second argument overrides the port:

~~~powershell
.\build\Release\mosaic-agent.exe 192.168.1.20 47832
~~~

The Agent captures its primary display and streams MJPEG frames to the Host. The Host's `remote-laptop` region should then show the laptop feed.

**Network security:** the current protocol has no authentication or encryption. Use it only on a trusted private LAN. Do not port-forward TCP 47832 or expose the Host listener to the public internet.

## Build

Requirements:

- Windows 10 version 2004 or later, x64.
- Visual Studio 2022 with the **Desktop development with C++** workload.
- CMake 3.24 or later.

Configure and build from a Developer PowerShell or a terminal where the Visual Studio C++ build tools are available:

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~

The GitHub Actions workflow builds Debug and Release and uploads both `mosaic-host.exe` and `mosaic-agent.exe` as downloadable artifacts. A successful CI run confirms compilation and the existing protocol/layout/transport tests; actual capture, streaming quality, and rendering still need to be verified on the Host PC, laptop, and TV.

## Architecture

- **Mosaic Host:** owns local capture, TCP receiving, JPEG decoding, layout, and final composition.
- **Mosaic Agent:** captures its primary display, encodes JPEG frames, and sends them to the Host.
- **Shared protocol:** defines versioned packet framing, handshake, heartbeat, VideoFrame metadata, and validated Host-to-Agent input events.
- **Shared layout:** defines normalised region geometry and fit modes independently of the renderer.
- **Renderer:** composes local and remote source textures into layout regions.

See [Architecture](docs/ARCHITECTURE.md), [Wire protocol](docs/PROTOCOL.md), [Roadmap](docs/ROADMAP.md), [Technical spikes](docs/TECHNICAL_SPIKES.md), and [Development setup](docs/DEV_SETUP.md).

## Technology

The first implementation is Windows-first and native C++20, built with CMake and MSVC. The Host uses Direct3D 11 and Windows Graphics Capture. The Agent uses Windows Graphics Capture, Direct3D 11 readback, and Windows Imaging Component. The current transport is TCP over the local network.

The next performance step is to replace synchronous CPU readback and software MJPEG with a bounded asynchronous pipeline and hardware H.264 where supported. That is a planned optimisation, not a current capability.

## Repository layout

~~~text
src/
  host/       Win32 Host, capture, TCP receiver, JPEG decoder and Direct3D renderer
  agent/      Remote display capture, JPEG encoding and TCP sender
  shared/     Versioned protocol, transport and layout
docs/         Architecture, roadmap, setup and technical decisions
tests/        Protocol, transport and layout tests
.github/      Windows build workflow
~~~

## Development principles

- Build and verify complete end-to-end vertical slices.
- Prefer GPU-resident frames; avoid unnecessary GPU-to-CPU readbacks.
- Keep capture, transport, decode, and composition separable for benchmarking.
- Treat authenticated pairing and encrypted transport as requirements before any release beyond a trusted-LAN prototype.
- Measure end-to-end latency, dropped frames, CPU/GPU use, and network throughput on the target hardware.

## Current non-goals

- Replacing the operating systems' window managers.
- Extending a desktop across computers as if they were physically attached monitors.
- Supporting macOS/Linux in the first release.
- Building a custom HDMI capture device or FPGA compositor.

## Licence

No licence has been selected yet. Do not assume the code is open-source until a licence is added.
