# Mosaic Agent

The first executable milestone is a connection/handshake client. It connects to the Host over the local network, sends a versioned Mosaic Agent Hello packet, validates the Host Welcome packet, and exchanges heartbeat packets.

Build with CMake on Windows, then run:

```powershell
mosaic-agent.exe <host-ip-address> [port]
```

The default TCP port is **47832**. Allow Mosaic Host through Windows Firewall on a trusted private network. Do not expose this unauthenticated prototype to the public internet.

**Not implemented yet:** display/window capture, video encoding, frame transmission, and input/audio forwarding. Those are the next milestones after the connection path is exercised on the two actual PCs.
