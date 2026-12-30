# Mosaic

**Unified Multi-Device Workspace**

Mosaic combines screens from independent computers into one configurable workspace on a single display. The first target is a Windows desktop connected to a TV, with a second Windows laptop sending its screen over the local network.

> **Project status:** early native prototype. The repository contains a Win32/Direct3D 11 test compositor with connected-display enumeration and target selection. Remote capture and streaming are not implemented yet.

## First usable milestone

Mosaic should be able to:

1. Run as a borderless full-screen application on a selected display (such as the TV connected to the Host PC).
2. Receive a live screen stream from another computer on the same local network.
3. Place that stream and a local Host-screen source into separate, resizable regions.
4. Keep the composite stable for at least 10 minutes at the TV's selected output resolution.

The first usable version is view-only. Remote keyboard/mouse control, audio routing, automatic device discovery, saved profiles, and multiple remote sources are later milestones.

## Current prototype

The Host creates a Win32 window, initialises a Direct3D 11 device and swap chain, and renders three coloured test regions in an asymmetric layout. It can enumerate connected displays and open its window on a selected monitor. It does not yet capture a real desktop or receive a remote stream.

Run in a normal window by default:

~~~powershell
.\build\Debug\mosaic-host.exe
~~~

List connected displays:

~~~powershell
.\build\Debug\mosaic-host.exe --list-displays
~~~

The display list uses zero-based indices. Select a display and cover it with a borderless window:

~~~powershell
.\build\Debug\mosaic-host.exe --fullscreen --display 1
~~~

Replace 1 with the index shown for your TV. If --display is omitted, Mosaic uses the primary display. Press **Escape** to exit.

## Initial architecture

- **Mosaic Host:** runs on the PC connected to the TV; owns the full-screen output, layout, decoding, and composition.
- **Mosaic Agent:** runs on each remote computer; captures its selected display/window and sends a compressed stream to the Host.
- **Shared protocol:** defines source identity, stream metadata, pairing, and layout configuration.
- **Renderer:** composes local and remote source textures into configurable rectangles.

See [Architecture](docs/ARCHITECTURE.md), [Roadmap](docs/ROADMAP.md), [Technical spikes](docs/TECHNICAL_SPIKES.md), and [Development setup](docs/DEV_SETUP.md).

## Platform and technology direction

The first implementation is Windows-first and native C++20, built with CMake and MSVC. The current rendering prototype uses Direct3D 11. Windows Graphics Capture and Desktop Duplication will be evaluated for capture. FFmpeg and Media Foundation are candidates for video encoding/decoding.

These are engineering decisions to validate, not claims that capture or streaming is already implemented. The transport and codec should be selected only after latency, quality, and stability tests on the actual desktop, laptop, and network.

## Build

Requirements:

- Windows 10 or later, x64.
- Visual Studio 2022 with the **Desktop development with C++** workload.
- CMake 3.24 or later.

Configure and build from a Developer PowerShell or a terminal where the Visual Studio C++ build tools are available:

~~~powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
~~~

Run the resulting executable from the corresponding configuration directory. To list displays or use a selected display:

~~~powershell
.\build\Release\mosaic-host.exe --list-displays
.\build\Release\mosaic-host.exe --fullscreen --display 1
~~~

The repository includes a Windows GitHub Actions build workflow that compiles Debug and Release and uploads each Host executable as a downloadable artifact. You can download the latest successful run's `mosaic-host-Release` artifact from the Actions tab without installing a compiler. A successful CI build is a compilation check; the rendering behaviour still needs to be tested on the actual Host PC and TV.

## Repository layout

~~~text
src/
  host/       Win32 Host window and Direct3D renderer
  agent/      Remote screen-capture sender (planned)
  shared/     Protocol types and shared utilities (planned)
docs/
  decisions/  Architecture decision records
tests/        Unit, integration, and performance tests (planned)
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
