# Mosaic Agent

The Agent captures its primary display with Windows Graphics Capture and a Direct3D 11 device. It reads back the newest captured frame, encodes it as JPEG using Windows Imaging Component (WIC), and sends it to the Host as a Mosaic VideoFrame packet over TCP. The current prototype targets approximately 10 frames per second and uses a JPEG quality setting of 0.72.

Build with CMake on Windows, then run:

```powershell
mosaic-agent.exe <host-ip-address> [port]
```

The default TCP port is **47832**. Allow Mosaic Host through Windows Firewall on a trusted private network. Do not expose this unauthenticated prototype to the public internet.

The Agent also receives Host-to-Agent input events and injects mouse, wheel, and keyboard actions into Windows. This is currently an unauthenticated trusted-LAN prototype; input forwarding is opt-in from the Host using F8 and has not yet been validated on the target hardware.

The current MJPEG path deliberately favours a straightforward end-to-end prototype over compression efficiency. It performs GPU-to-CPU readback and software JPEG encoding, so high resolutions or high frame rates can consume substantial CPU, memory bandwidth, and network bandwidth. Hardware H.264, bounded asynchronous queues, display/window selection, authentication, and audio forwarding remain future work.
