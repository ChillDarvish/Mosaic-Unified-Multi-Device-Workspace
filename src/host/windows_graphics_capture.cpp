#include "windows_graphics_capture.h"

#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/base.h>

#include <atomic>

using namespace winrt;
using namespace Windows::Graphics::Capture;
using namespace Windows::Graphics::DirectX;
using namespace Windows::Graphics::DirectX::Direct3D11;

struct WindowsGraphicsCapture::Impl
{
    Direct3D11CaptureFramePool framePool{ nullptr };
    GraphicsCaptureSession session{ nullptr };
    event_token frameArrivedToken{};
    std::atomic<std::uint64_t> framesReceived{ 0 };
    std::atomic<UINT> frameWidth{ 0 };
    std::atomic<UINT> frameHeight{ 0 };
    bool apartmentInitialised = false;
};

WindowsGraphicsCapture::WindowsGraphicsCapture()
    : impl_(std::make_unique<Impl>())
{
}

WindowsGraphicsCapture::~WindowsGraphicsCapture()
{
    Stop();
}

bool WindowsGraphicsCapture::Start(
    HWND excludedWindow,
    HMONITOR targetMonitor,
    ID3D11Device* d3dDevice,
    std::wstring& error)
{
    Stop();

    if (excludedWindow == nullptr || targetMonitor == nullptr || d3dDevice == nullptr)
    {
        error = L"Desktop capture received an invalid window, monitor, or Direct3D device.";
        return false;
    }

    try
    {
        init_apartment(apartment_type::multi_threaded);
        impl_->apartmentInitialised = true;

        if (!GraphicsCaptureSession::IsSupported())
        {
            error = L"Windows Graphics Capture is not supported by this Windows installation.";
            Stop();
            return false;
        }

        // Keep Mosaic's own output window out of the captured desktop image.
        if (!SetWindowDisplayAffinity(excludedWindow, WDA_EXCLUDEFROMCAPTURE))
        {
            error = L"Windows could not exclude the Mosaic window from capture. "
                L"Windows 10 version 2004 or later is required for this capture mode.";
            Stop();
            return false;
        }

        ComPtr<IDXGIDevice> dxgiDevice;
        const HRESULT queryResult = d3dDevice->QueryInterface(IID_PPV_ARGS(
            dxgiDevice.GetAddressOf()));
        if (FAILED(queryResult))
        {
            error = L"Could not obtain the DXGI device for Windows Graphics Capture.";
            Stop();
            return false;
        }

        com_ptr<::IInspectable> inspectableDevice;
        const HRESULT wrapResult = CreateDirect3D11DeviceFromDXGIDevice(
            dxgiDevice.Get(), inspectableDevice.put());
        if (FAILED(wrapResult))
        {
            error = L"Could not create the Windows Runtime Direct3D device.";
            Stop();
            return false;
        }

        const auto winrtDevice = inspectableDevice.as<IDirect3DDevice>();

        const auto interop = get_activation_factory<
            GraphicsCaptureItem, IGraphicsCaptureItemInterop>();

        GraphicsCaptureItem item{ nullptr };
        const HRESULT itemResult = interop->CreateForMonitor(
            targetMonitor,
            guid_of<GraphicsCaptureItem>(),
            put_abi(item));
        if (FAILED(itemResult))
        {
            error = L"Could not create a capture item for the selected display.";
            Stop();
            return false;
        }

        const auto itemSize = item.Size();
        if (itemSize.Width <= 0 || itemSize.Height <= 0)
        {
            error = L"The selected display reported invalid capture dimensions.";
            Stop();
            return false;
        }

        impl_->framePool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrtDevice,
            DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            itemSize);

        impl_->frameArrivedToken = impl_->framePool.FrameArrived(
            [this](const Direct3D11CaptureFramePool& sender, const IInspectable&)
            {
                try
                {
                    auto frame = sender.TryGetNextFrame();
                    if (frame)
                    {
                        const auto size = frame.ContentSize();
                        impl_->frameWidth.store(static_cast<UINT>(size.Width));
                        impl_->frameHeight.store(static_cast<UINT>(size.Height));
                        impl_->framesReceived.fetch_add(1);
                    }
                }
                catch (const hresult_error& exception)
                {
                    OutputDebugStringW(exception.message().c_str());
                    OutputDebugStringW(L"\n");
                }
            });

        impl_->session = impl_->framePool.CreateCaptureSession(item);
        impl_->session.IsCursorCaptureEnabled(true);
        impl_->session.StartCapture();
        return true;
    }
    catch (const hresult_error& exception)
    {
        error = L"Windows Graphics Capture failed to start. HRESULT: "
            + std::to_wstring(static_cast<unsigned long>(exception.code()));
        Stop();
        return false;
    }
}

void WindowsGraphicsCapture::Stop() noexcept
{
    if (!impl_)
    {
        return;
    }

    try
    {
        if (impl_->framePool)
        {
            if (impl_->frameArrivedToken.value != 0)
            {
                impl_->framePool.FrameArrived(impl_->frameArrivedToken);
                impl_->frameArrivedToken = {};
            }
        }

        if (impl_->session)
        {
            impl_->session.Close();
            impl_->session = nullptr;
        }

        if (impl_->framePool)
        {
            impl_->framePool.Close();
            impl_->framePool = nullptr;
        }
    }
    catch (...)
    {
        // Shutdown is best-effort; never allow a WinRT exception to escape a destructor.
    }

    impl_->framesReceived.store(0);
    impl_->frameWidth.store(0);
    impl_->frameHeight.store(0);

    if (impl_->apartmentInitialised)
    {
        uninit_apartment();
        impl_->apartmentInitialised = false;
    }
}

std::uint64_t WindowsGraphicsCapture::FramesReceived() const noexcept
{
    return impl_->framesReceived.load();
}

UINT WindowsGraphicsCapture::FrameWidth() const noexcept
{
    return impl_->frameWidth.load();
}

UINT WindowsGraphicsCapture::FrameHeight() const noexcept
{
    return impl_->frameHeight.load();
}
