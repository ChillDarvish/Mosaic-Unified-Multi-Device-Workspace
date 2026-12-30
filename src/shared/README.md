# Shared

This directory contains transport-independent types used by both the Host and Agent.

- `protocol.h/.cpp` define the versioned, big-endian packet header.
- `layout.h/.cpp` define normalised layout regions, source IDs, fit modes, z-order, and validation.\n- `tcp_channel.h/.cpp` provide bounded TCP send/receive helpers used by the Host and Agent.
- Message identifiers cover handshake, video, keepalive, shutdown, and errors.
- The wire header is unit-tested independently of the Host renderer.

Keep Win32 windowing, Direct3D, capture, and UI-specific types out of this directory. Payload schemas and device identity are the next protocol tasks; the protocol module currently establishes packet framing only. Layouts are currently in-memory types and are not yet serialised.
