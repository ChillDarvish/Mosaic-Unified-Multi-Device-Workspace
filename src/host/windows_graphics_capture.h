#pragma once

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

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
        ID3D11Device* d3dDevice, ID3D11DeviceContext* context, std::wstring& error,
        bool captureCursor = false);
    void Stop() noexcept;

    [[nodiscard]] std::uint64_t FramesReceived() const noexcept;
    [[nodiscard]] double AverageCallbackMs() const noexcept;
    [[nodiscard]] double MaximumCallbackMs() const noexcept;
    [[nodiscard]] double AverageFrameIntervalMs() const noexcept;
    [[nodiscard]] double MaximumFrameIntervalMs() const noexcept;
    [[nodiscard]] double LatestFrameAgeMs() const noexcept;
    [[nodiscard]] double AverageCallbackFrameAgeMs() const noexcept;
    [[nodiscard]] double MaximumCallbackFrameAgeMs() const noexcept;
    [[nodiscard]] UINT FrameWidth() const noexcept;
    [[nodiscard]] UINT FrameHeight() const noexcept;
    void GetLatestFrame(ID3D11ShaderResourceView** view) const noexcept;
    void GetLatestTexture(ID3D11Texture2D** texture) const noexcept;
    [[nodiscard]] bool CopyLatestFrameTo(ID3D11Texture2D* destination) const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
