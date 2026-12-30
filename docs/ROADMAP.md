# Roadmap

## M0 — Repository and environment baseline

- [x] Add CMake, build conventions, and a Windows CI workflow.
- [x] Add a minimal native Win32 Host window.
- [ ] Confirm Windows versions on Host and Agent.
- [ ] Confirm TV output resolution and refresh rate.
- [ ] Confirm whether Host and Agent use Ethernet, Wi-Fi, or mixed links.
- [ ] Add selection of the target display rather than assuming the primary display.

**Exit condition:** a clean build runs on the Host and opens/closes a borderless window on the TV without disturbing the PC's normal desktop session.

## M1 — Local compositor proof

- [x] Create a Direct3D 11 device and swap chain.
- [x] Render three coloured test regions in an asymmetric layout.
- [x] Add initial resize handling.
- [x] Preserve source aspect ratio when fitting a captured frame into a layout region.
- [x] Validate normalised coordinates, unique region IDs, fit modes, and region limits.
- [x] Replace hard-coded panel coordinates with a reusable, validated layout data model.
- [ ] Verify resizing and display changes on the actual TV.

**Exit condition:** multiple synthetic sources render in an asymmetric layout at the TV's output resolution.

## M2 — Local screen capture

- [x] Add a Windows Graphics Capture probe for the selected Host display.
- [x] Start capture using the Host Direct3D 11 device and count acquired frames.
- [x] Request exclusion of the Mosaic output window with `WDA_EXCLUDEFROMCAPTURE`.
- [ ] Verify frame acquisition, dimensions, and self-exclusion on the actual Host PC.
- [x] Pass captured GPU textures into the compositor.
- [x] Add a one-frame waitable presentation queue to reduce render backlog.
- [ ] Verify stable frame pacing and self-exclusion on the actual Host PC.

**Exit condition:** the Host desktop appears as a live source without capturing the Mosaic output window.

## M3 — Remote Agent and stream

- [ ] Build the Agent capture path on the laptop.
- [ ] Benchmark hardware H.264 encoding and software fallback.
- [ ] Choose a local-LAN transport after measuring latency and packet loss.
- [ ] Implement receiver, jitter handling, decode, and reconnect behaviour.
- [ ] Add basic pairing; keep the prototype restricted to a trusted LAN.

**Exit condition:** the laptop appears as a live source on the Host for 10 minutes without a crash or unbounded memory growth.

## M4 — First usable Mosaic build

- [ ] Put the local Host source and remote Agent source in separate layout regions.
- [ ] Add a minimal layout editor or a few editable presets.
- [ ] Add source status, reconnect, and graceful shutdown.
- [ ] Package a repeatable Windows build.

**Exit condition:** the two-computer use case works end-to-end on the actual TV setup.

## M5 — Interaction and product features

- [x] Define and validate Host-to-Agent input event packets.
- [x] Queue and transmit Host input events over the existing TCP session.
- [x] Inject pointer, mouse-button, wheel, and virtual-key events on the Agent.
- [x] Add F8 opt-in remote-control focus and retain Ctrl+Alt+M as a global escape.
- [ ] Verify input routing, focus loss, and button/key release behaviour on the actual two-PC setup.
- [ ] Add secure pairing and encrypted transport suitable for broader use.
- [ ] Add audio capture, selection, and routing.
- [ ] Add automatic discovery, multiple Agents, and saved profiles.
- [ ] Add installer, update strategy, diagnostics, and documentation.

These milestones are deliberately ordered by technical risk. Do not build profiles, audio, or a polished layout editor before M3 proves that capture, transport, decoding, and composition work together.
