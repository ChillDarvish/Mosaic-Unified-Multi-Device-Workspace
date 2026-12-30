# Mosaic

**Unified Multi-Device Workspace**

Mosaic combines screens from independent computers into one configurable workspace on a single display. The first target is a Windows desktop connected to a TV, with a second Windows laptop sending its screen over the local network.

> **Project status:** early native prototype. The Host captures its selected display with Windows Graphics Capture and composites it with placeholder regions using Direct3D 11. A versioned Host/Agent wire header is defined and tested; Agent capture, encoding, transport, and decoding are not implemented yet.

## First usable milestone

Mosaic should be able to:

1. Run as a borderless full-screen application on a selected display (such as the TV connected to the Host PC).
2. Receive a live screen stream from another computer on the same local network.
3. Place that stream and a local Host-screen source into separate, resizable regions.
4. Keep the composite stable for at least 10 minutes at the TV's selected output resolution.

The first usable version is view-only. Remote keyboard/mouse control, audio routing, automatic device discovery, saved profiles, and multiple remote sources are later milestones.

## Current prototype

The Host creates a Win32 window and Direct3D 11 device, captures the selected display through Windows Graphics Capture, and renders the captured desktop in the large region of an asymmetric layout. The other two regions are placeholders. The flip-model swap chain uses a one-frame presentation queue. Regions are now defined by a validated, normalised layout model rather than renderer-owned coordinates. No remote stream is received yet.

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

## Initial architecture

- **Mosaic Host:** runs on the PC connected to the TV; owns the full-screen output, layout, decoding, and composition.
- **Mosaic Agent:** runs on each remote computer; captures its selected display/window and sends a compressed stream to the Host.
- **Shared protocol:** defines versioned packet framing and message identifiers; payload schemas and pairing are still to come.
- **Shared layout:** defines normalised region geometry and fit modes independently of the renderer.
- **Renderer:** composes local and remote source textures into configurable rectangles.

See [Architecture](docs/ARCHITECTURE.md), [Wire protocol](docs/PROTOCOL.md), [Roadmap](docs/ROADMAP.md), [Technical spikes](docs/TECHNICAL_SPIKES.md), and [Development setup](docs/DEV_SETUP.md).

## Platform and technology direction

The first implementation is Windows-first and native C++20, built with CMake and MSVC. The Host currently uses Direct3D 11 and Windows Graphics Capture. Desktop Duplication remains a benchmark candidate if capture cadence or latency proves inadequate. Media Foundation and FFmpeg remain candidates for H.264 encoding/decoding.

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
ctest --test-dir build -C Release --output-on-failure
~~~

Run the resulting executable from the corresponding configuration directory. To list displays or use a selected display:

~~~powershell
.\build\Release\mosaic-host.exe --list-displays
.\build\Release\mosaic-host.exe --fullscreen --display 1
~~~

The repository includes a Windows GitHub Actions build workflow that compiles Debug and Release and uploads each Host executable as a downloadable artifact. You can download the latest successful run's `mosaic-host-Release` artifact from the Actions tab without installing a compiler. CI builds Debug and Release and runs the protocol unit tests. A successful CI run is a compilation/test check; rendering and capture behaviour still need to be verified on the actual Host PC and TV.

## Repository layout

~~~text
src/
  host/       Win32 Host window and Direct3D renderer
  agent/      Remote screen-capture sender (planned)
  shared/     Versioned Host/Agent wire protocol
docs/
  decisions/  Architecture decision records
tests/        Protocol unit tests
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
