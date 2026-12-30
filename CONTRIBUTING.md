# Contributing

Mosaic is an early Windows-native prototype. Read the relevant architecture and technical-spike notes before implementing a subsystem.

## Working rules

- Keep changes focused on one subsystem or milestone.
- Include reproduction steps for bugs and measurements for performance changes.
- Do not commit build output, binaries, credentials, pairing codes, or machine-specific configuration.
- Do not expose prototype streaming ports to the public internet.
- Record material architectural changes as Architecture Decision Records in `docs/decisions/`.
- Keep capture, transport, decoding, and composition independently testable.
- Prefer a measured implementation over choosing a library or protocol based on assumptions.

## Development environment

The initial Host is Windows x64, using MSVC, CMake, C++20, Win32, and Direct3D 11. See [Development setup](docs/DEV_SETUP.md).
