# Mosaic Agent

The Agent currently captures the primary display with Windows Graphics Capture using a Direct3D 11 device. It also connects to the Host over the local network, sends a versioned Mosaic Agent Hello packet, validates the Host Welcome packet, and exchanges heartbeat packets.

Build with CMake on Windows, then run:

```powershell
mosaic-agent.exe <host-ip-address> [port]
```

The default TCP port is **47832**. Allow Mosaic Host through Windows Firewall on a trusted private network. Do not expose this unauthenticated prototype to the public internet.

**Not implemented yet:** video encoding, frame transmission, display/window selection, and input/audio forwarding. Capture currently runs locally on the Agent and reports dimensions/frame counts; no desktop pixels are sent to the Host yet.
