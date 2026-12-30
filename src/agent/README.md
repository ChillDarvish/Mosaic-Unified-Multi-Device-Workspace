# Mosaic Agent

The current Agent executable is a TCP control-channel smoke test. It connects to an explicitly enabled Host listener, sends a Hello payload with its primary display dimensions and a generated device identifier, receives the Welcome negotiation, exchanges one Ping/Pong, and sends Goodbye.

It deliberately advertises no video codec because desktop capture and encoding are not implemented yet. A successful handshake is not a working screen stream.

## Run

On the Host PC, start Mosaic with the listener explicitly enabled:

~~~powershell
.\build\Release\mosaic-host.exe --display 1 --listen --port 47890
~~~

On the laptop, connect to the Host PC's private LAN IPv4 address:

~~~powershell
.\build\Release\mosaic-agent.exe --host 192.168.10.10 --port 47890
~~~

Replace the address with the Host PC's actual LAN address. Permit the application through Windows Firewall only on private networks when prompted.

## Security

The current listener has no authentication or encryption and binds to all IPv4 interfaces. It is disabled by default. Use it only on a trusted private LAN, do not configure port forwarding, and disable it by closing Mosaic when finished. Authenticated pairing and encrypted transport are required before any broader use.
