# ADR 0001: Host-and-Agent architecture

- **Status:** Proposed
- **Date:** 2026-12-30

## Context

The TV is connected to the desktop PC. The laptop is a second independent Windows computer. The TV does not need native multi-view support if the PC produces one already-composited video output.

## Decision

The desktop PC will run the Mosaic Host and own the final display composition. The laptop will run a Mosaic Agent that captures and streams its selected screen to the Host. The Host will compose the remote stream with a local screen source.

## Reasons

- The Host is physically connected to the TV, so the final composition is generated at the output device.
- The Agent can be lightweight and can be installed on additional computers later.
- Capture, transport, decoding, layout, and rendering remain separable components.
- The architecture avoids HDMI output-to-output wiring and does not require the TV to support PBP/PIP.

## Consequences

- The Host must decode remote streams and perform all composition.
- Network quality affects remote-source latency and quality.
- Capturing the Host desktop without capturing the Mosaic output itself is a first-class technical risk and must be tested early.
- The first milestone is view-only; interactive input forwarding is deferred.
