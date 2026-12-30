# Development setup

## Required tools

- Windows 10 or later, x64.
- Visual Studio 2022 with the **Desktop development with C++** workload.
- CMake 3.24 or later.
- A Direct3D 11-capable graphics driver.

The Host links against Windows SDK libraries for Direct3D 11, DXGI, and HLSL shader compilation. The first prototype does not need a third-party graphics or UI framework.

## Configure and build

Open a Developer PowerShell for Visual Studio 2022, then run from the repository root:

~~~powershell
cmake -S . -B build -A x64
cmake --build build --config Debug
~~~

Run the app:

~~~powershell
.\build\Debug\mosaic-host.exe
~~~

The app starts in a normal window. Press Escape to close it.

## Full-screen output

The optional `--fullscreen` argument creates a borderless window covering the primary display:

~~~powershell
.\build\Debug\mosaic-host.exe --fullscreen
~~~

For the first TV test, make the TV the primary display in Windows Display settings before launching with this option. The application does not yet enumerate displays or offer a display picker. Press Escape to exit.

## Expected result

The renderer clears to a dark background and displays three coloured rectangles:

- one large region on the left;
- two smaller regions stacked on the right.

These are synthetic test regions, not captured screens. Their purpose is to validate Direct3D initialisation, swap-chain presentation, resize handling, and the basic asymmetric layout.

## Troubleshooting

- If CMake cannot find a compiler, use the Visual Studio Developer PowerShell or install the C++ workload.
- If device creation fails, update or reinstall the graphics driver and verify that Direct3D 11 is available.
- If the full-screen window opens on the wrong display, exit with Escape, set the intended TV as the primary display, and try again.
