# Tests

Planned test groups:

- Unit: layout validation, coordinate conversion, protocol parsing.
- Integration: Agent-to-Host connection, resolution changes, reconnects.
- Performance: frame pacing, encode/decode timings, end-to-end latency, CPU/GPU/memory use.

The current Direct3D test compositor requires Windows and a working D3D11 device. Its first validation is performed by building and running it on the target Host PC.
