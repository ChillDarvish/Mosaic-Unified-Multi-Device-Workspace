#pragma once

#include <windows.h>
#include <d3d11.h>

#include <cstdint>
#include <memory>
#include <string>

class WindowsGraphicsCapture final
{
public:
    WindowsGraphicsCapture();
    ~WindowsGraphicsCapture();

    WindowsGraphicsCapture(const WindowsGraphicsCapture&) = delete;
    WindowsGraphicsCapture& operator=(const WindowsGraphicsCapture&) = delete;

    bool Start(HWND excludedWindow, HMONITOR targetMonitor,
        ID3D11Device* d3dDevice, std::wstring& error);
    void Stop() noexcept;

    [[nodiscard]] std::uint64_t FramesReceived() const noexcept;
    [[nodiscard]] UINT FrameWidth() const noexcept;
    [[nodiscard]] UINT FrameHeight() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
