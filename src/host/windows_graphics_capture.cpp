#include "windows_graphics_capture.h"

#include <d3d11_4.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/base.h>

#include <wrl/client.h>

#include <atomic>
#include <mutex>

namespace wgc = winrt::Windows::Graphics::Capture;
namespace dx = winrt::Windows::Graphics::DirectX;
namespace d3d = winrt::Windows::Graphics::DirectX::Direct3D11;

struct WindowsGraphicsCapture::Impl
{
    wgc::Direct3D11CaptureFramePool framePool{ nullptr };
    wgc::GraphicsCaptureSession session{ nullptr };
    winrt::event_token frameArrivedToken{};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    mutable std::mutex textureMutex;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> latestTexture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> latestView;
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
    ID3D11DeviceContext* context,
    std::wstring& error)
{
    Stop();

    if (excludedWindow == nullptr || targetMonitor == nullptr || d3dDevice == nullptr || context == nullptr)
    {
        error = L"Desktop capture received an invalid window, monitor, or Direct3D device.";
        return false;
    }

    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        impl_->apartmentInitialised = true;
        impl_->device = d3dDevice;
        impl_->context = context;

        // WGC callbacks and the render loop share the immediate context.
        Microsoft::WRL::ComPtr<ID3D11Multithread> multithread;
        if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(multithread.GetAddressOf()))))
            multithread->SetMultithreadProtected(TRUE);

        if (!wgc::GraphicsCaptureSession::IsSupported())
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

        Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
        const HRESULT queryResult = d3dDevice->QueryInterface(IID_PPV_ARGS(
            dxgiDevice.GetAddressOf()));
        if (FAILED(queryResult))
        {
            error = L"Could not obtain the DXGI device for Windows Graphics Capture.";
            Stop();
            return false;
        }

        winrt::com_ptr<::IInspectable> inspectableDevice;
        const HRESULT wrapResult = CreateDirect3D11DeviceFromDXGIDevice(
            dxgiDevice.Get(), inspectableDevice.put());
        if (FAILED(wrapResult))
        {
            error = L"Could not create the Windows Runtime Direct3D device.";
            Stop();
            return false;
        }

        const auto winrtDevice = inspectableDevice.as<d3d::IDirect3DDevice>();

        const auto interop = winrt::get_activation_factory<
            wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();

        wgc::GraphicsCaptureItem item{ nullptr };
        const HRESULT itemResult = interop->CreateForMonitor(
            targetMonitor,
            winrt::guid_of<wgc::GraphicsCaptureItem>(),
            winrt::put_abi(item));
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

        impl_->framePool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
            winrtDevice,
            dx::DirectXPixelFormat::B8G8R8A8UIntNormalized,
            2,
            itemSize);

        impl_->frameArrivedToken = impl_->framePool.FrameArrived(
            [this](const wgc::Direct3D11CaptureFramePool& sender,
                const winrt::Windows::Foundation::IInspectable&)
            {
                try
                {
                    // If capture processing ever falls behind, discard stale queued
                    // frames and process only the newest available frame. A live
                    // desktop preview should favour freshness over displaying every
                    // intermediate frame.
                    auto frame = sender.TryGetNextFrame();
                    if (!frame) return;

                    while (auto newerFrame = sender.TryGetNextFrame())
                    {
                        frame = std::move(newerFrame);
                    }

                    {
                        const auto size = frame.ContentSize();
                        const UINT width = static_cast<UINT>(size.Width);
                        const UINT height = static_cast<UINT>(size.Height);
                        if (width == 0 || height == 0) return;

                        auto access = frame.Surface().as<
                            ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
                        Microsoft::WRL::ComPtr<ID3D11Texture2D> source;
                        if (FAILED(access->GetInterface(IID_PPV_ARGS(source.GetAddressOf()))))
                            return;

                        D3D11_TEXTURE2D_DESC desc{};
                        source->GetDesc(&desc);
                        std::lock_guard<std::mutex> lock(impl_->textureMutex);
                        D3D11_TEXTURE2D_DESC target = desc;
                        target.Usage = D3D11_USAGE_DEFAULT;
                        target.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                        target.CPUAccessFlags = 0;
                        target.MiscFlags = 0;
                        target.MipLevels = 1;
                        target.ArraySize = 1;
                        target.SampleDesc.Count = 1;
                        target.SampleDesc.Quality = 0;

                        D3D11_TEXTURE2D_DESC current{};
                        if (impl_->latestTexture) impl_->latestTexture->GetDesc(&current);
                        if (!impl_->latestTexture || current.Width != target.Width
                            || current.Height != target.Height || current.Format != target.Format)
                        {
                            impl_->latestTexture.Reset();
                            impl_->latestView.Reset();
                            if (FAILED(impl_->device->CreateTexture2D(&target, nullptr,
                                impl_->latestTexture.GetAddressOf()))) return;
                            if (FAILED(impl_->device->CreateShaderResourceView(
                                impl_->latestTexture.Get(), nullptr, impl_->latestView.GetAddressOf())))
                            {
                                impl_->latestTexture.Reset();
                                return;
                            }
                        }
                        impl_->context->CopyResource(impl_->latestTexture.Get(), source.Get());
                        impl_->frameWidth.store(width);
                        impl_->frameHeight.store(height);
                        impl_->framesReceived.fetch_add(1);
                    }
                }
                catch (const winrt::hresult_error& exception)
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
    catch (const winrt::hresult_error& exception)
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
        if (impl_->framePool && impl_->frameArrivedToken.value != 0)
        {
            impl_->framePool.FrameArrived(impl_->frameArrivedToken);
            impl_->frameArrivedToken = {};
        }

        // Releasing the projected WinRT references tears down the session and
        // frame pool. Calling IClosable::Close() here triggers an MSVC/CppWinRT
        // C3779 issue with the Windows SDK projection used by the CI image.
        impl_->session = nullptr;
        impl_->framePool = nullptr;
    }
    catch (...)
    {
        // Shutdown is best-effort; never allow a WinRT exception to escape a destructor.
    }

    { std::lock_guard<std::mutex> lock(impl_->textureMutex); impl_->latestView.Reset(); impl_->latestTexture.Reset(); }
    impl_->context.Reset();
    impl_->device.Reset();
    impl_->framesReceived.store(0);
    impl_->frameWidth.store(0);
    impl_->frameHeight.store(0);

    if (impl_->apartmentInitialised)
    {
        winrt::uninit_apartment();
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

void WindowsGraphicsCapture::GetLatestFrame(ID3D11ShaderResourceView** view) const noexcept
{
    if (view == nullptr) return;
    *view = nullptr;
    std::lock_guard<std::mutex> lock(impl_->textureMutex);
    if (impl_->latestView)
    {
        impl_->latestView->AddRef();
        *view = impl_->latestView.Get();
    }
}
