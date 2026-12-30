# Shared

This directory contains transport-independent types used by both the Host and Agent.

- `protocol.h/.cpp` define the versioned, big-endian packet header.
- Message identifiers cover handshake, video, keepalive, shutdown, and errors.
- The wire header is unit-tested independently of the Host renderer.

Keep Win32 windowing, Direct3D, capture, and UI-specific types out of this directory. Payload schemas and device identity are the next protocol tasks; the current module only establishes packet framing.
