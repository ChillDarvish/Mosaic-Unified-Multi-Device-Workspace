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

namespace
{
    void UpdateMaximum(std::atomic<std::uint64_t>& maximum, std::uint64_t value) noexcept
    {
        auto current = maximum.load(std::memory_order_relaxed);
        while (value > current && !maximum.compare_exchange_weak(
            current, value, std::memory_order_relaxed))
        {
        }
    }
}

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
    LARGE_INTEGER qpcFrequency{};
    std::atomic<std::uint64_t> callbackTicksTotal{ 0 };
    std::atomic<std::uint64_t> callbackCount{ 0 };
    std::atomic<std::uint64_t> callbackTicksMaximum{ 0 };
    std::atomic<std::uint64_t> frameIntervalTicksTotal{ 0 };
    std::atomic<std::uint64_t> frameIntervalCount{ 0 };
    std::atomic<std::uint64_t> frameIntervalTicksMaximum{ 0 };
    std::atomic<std::int64_t> lastFrameSystemTime{ 0 };
    std::atomic<std::int64_t> latestFrameSystemTime{ 0 };
    std::atomic<std::uint64_t> callbackFrameAgeTicksTotal{ 0 };
    std::atomic<std::uint64_t> callbackFrameAgeCount{ 0 };
    std::atomic<std::uint64_t> callbackFrameAgeTicksMaximum{ 0 };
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
    std::wstring& error,
    bool captureCursor)
{
    Stop();

    if (targetMonitor == nullptr || d3dDevice == nullptr || context == nullptr)
    {
        error = L"Desktop capture received an invalid monitor or Direct3D device.";
        return false;
    }

    try
    {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        impl_->apartmentInitialised = true;
        QueryPerformanceFrequency(&impl_->qpcFrequency);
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

        // The Host excludes its own output window to prevent recursive capture.
        // A headless Agent has no Mosaic output window, so exclusion is optional.
        if (excludedWindow != nullptr
            && !SetWindowDisplayAffinity(excludedWindow, WDA_EXCLUDEFROMCAPTURE))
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
                LARGE_INTEGER callbackStart{};
                QueryPerformanceCounter(&callbackStart);
                try
                {
                    // Consume all queued frames and process only the newest one.
                    // This prevents the Host from displaying stale frames if the
                    // callback is briefly delayed by the system or GPU driver.
                    auto frame = sender.TryGetNextFrame();
                    if (!frame) return;

                    while (auto newerFrame = sender.TryGetNextFrame())
                    {
                        frame = std::move(newerFrame);
                    }

                    // Use the capture frame's own timestamp, not callback arrival time.
                    // This measures when Windows produced the frame, independent of
                    // callback scheduling and the time spent draining the frame pool.
                    const auto frameSystemTime = frame.SystemRelativeTime().count();

                    // Measure how old the compositor frame already is when the
                    // FrameArrived worker callback begins processing it.
                    if (impl_->qpcFrequency.QuadPart > 0)
                    {
                        const double callbackStart100ns =
                            static_cast<double>(callbackStart.QuadPart) * 10000000.0
                            / static_cast<double>(impl_->qpcFrequency.QuadPart);
                        const double age100ns = callbackStart100ns
                            - static_cast<double>(frameSystemTime);
                        if (age100ns >= 0.0
                            && age100ns <= static_cast<double>(UINT64_MAX))
                        {
                            const auto ageTicks = static_cast<std::uint64_t>(age100ns);
                            impl_->callbackFrameAgeTicksTotal.fetch_add(
                                ageTicks, std::memory_order_relaxed);
                            impl_->callbackFrameAgeCount.fetch_add(
                                1, std::memory_order_relaxed);
                            UpdateMaximum(impl_->callbackFrameAgeTicksMaximum, ageTicks);
                        }
                    }

                    const auto previousFrameSystemTime = impl_->lastFrameSystemTime.exchange(
                        frameSystemTime, std::memory_order_relaxed);
                    if (previousFrameSystemTime > 0 && frameSystemTime > previousFrameSystemTime)
                    {
                        const auto interval = static_cast<std::uint64_t>(
                            frameSystemTime - previousFrameSystemTime);
                        impl_->frameIntervalTicksTotal.fetch_add(interval, std::memory_order_relaxed);
                        impl_->frameIntervalCount.fetch_add(1, std::memory_order_relaxed);
                        UpdateMaximum(impl_->frameIntervalTicksMaximum, interval);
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
                        impl_->latestFrameSystemTime.store(frameSystemTime, std::memory_order_relaxed);
                    }

                    LARGE_INTEGER callbackEnd{};
                    QueryPerformanceCounter(&callbackEnd);
                    if (callbackEnd.QuadPart >= callbackStart.QuadPart)
                    {
                        const auto elapsed = static_cast<std::uint64_t>(
                            callbackEnd.QuadPart - callbackStart.QuadPart);
                        impl_->callbackTicksTotal.fetch_add(elapsed, std::memory_order_relaxed);
                        impl_->callbackCount.fetch_add(1, std::memory_order_relaxed);
                        UpdateMaximum(impl_->callbackTicksMaximum, elapsed);
                    }
                }
                catch (const winrt::hresult_error& exception)
                {
                    OutputDebugStringW(exception.message().c_str());
                    OutputDebugStringW(L"\n");
                }
            });

        impl_->session = impl_->framePool.CreateCaptureSession(item);
        // The Host keeps the OS cursor. Remote Agents enable cursor capture so
        // their pointer is visible in the streamed desktop image.
        impl_->session.IsCursorCaptureEnabled(captureCursor);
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
    impl_->callbackTicksTotal.store(0);
    impl_->callbackCount.store(0);
    impl_->callbackTicksMaximum.store(0);
    impl_->frameIntervalTicksTotal.store(0);
    impl_->frameIntervalCount.store(0);
    impl_->frameIntervalTicksMaximum.store(0);
    impl_->lastFrameSystemTime.store(0);
    impl_->latestFrameSystemTime.store(0);
    impl_->callbackFrameAgeTicksTotal.store(0);
    impl_->callbackFrameAgeCount.store(0);
    impl_->callbackFrameAgeTicksMaximum.store(0);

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

double WindowsGraphicsCapture::AverageCallbackMs() const noexcept
{
    const auto count = impl_->callbackCount.load(std::memory_order_relaxed);
    const auto frequency = impl_->qpcFrequency.QuadPart;
    if (count == 0 || frequency <= 0) return 0.0;
    return (static_cast<double>(impl_->callbackTicksTotal.load(std::memory_order_relaxed))
        * 1000.0) / (static_cast<double>(frequency) * static_cast<double>(count));
}

double WindowsGraphicsCapture::MaximumCallbackMs() const noexcept
{
    const auto frequency = impl_->qpcFrequency.QuadPart;
    if (frequency <= 0) return 0.0;
    return (static_cast<double>(impl_->callbackTicksMaximum.load(std::memory_order_relaxed))
        * 1000.0) / static_cast<double>(frequency);
}

double WindowsGraphicsCapture::AverageFrameIntervalMs() const noexcept
{
    const auto count = impl_->frameIntervalCount.load(std::memory_order_relaxed);
    if (count == 0) return 0.0;
    // SystemRelativeTime is expressed in 100-nanosecond units.
    return static_cast<double>(impl_->frameIntervalTicksTotal.load(std::memory_order_relaxed))
        / (10000.0 * static_cast<double>(count));
}

double WindowsGraphicsCapture::MaximumFrameIntervalMs() const noexcept
{
    return static_cast<double>(impl_->frameIntervalTicksMaximum.load(std::memory_order_relaxed))
        / 10000.0;
}

double WindowsGraphicsCapture::LatestFrameAgeMs() const noexcept
{
    const auto frameTime = impl_->latestFrameSystemTime.load(std::memory_order_relaxed);
    const auto frequency = impl_->qpcFrequency.QuadPart;
    if (frameTime <= 0 || frequency <= 0)
        return -1.0;

    LARGE_INTEGER now{};
    if (!QueryPerformanceCounter(&now) || now.QuadPart < 0)
        return -1.0;

    // SystemRelativeTime is QPC time expressed in 100-nanosecond units.
    const double now100ns = static_cast<double>(now.QuadPart) * 10000000.0
        / static_cast<double>(frequency);
    const double age100ns = now100ns - static_cast<double>(frameTime);
    if (age100ns < 0.0)
        return -1.0;

    return age100ns / 10000.0;
}

double WindowsGraphicsCapture::AverageCallbackFrameAgeMs() const noexcept
{
    const auto count = impl_->callbackFrameAgeCount.load(std::memory_order_relaxed);
    if (count == 0) return 0.0;
    return static_cast<double>(
        impl_->callbackFrameAgeTicksTotal.load(std::memory_order_relaxed))
        / (10000.0 * static_cast<double>(count));
}

double WindowsGraphicsCapture::MaximumCallbackFrameAgeMs() const noexcept
{
    return static_cast<double>(
        impl_->callbackFrameAgeTicksMaximum.load(std::memory_order_relaxed))
        / 10000.0;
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

void WindowsGraphicsCapture::GetLatestTexture(ID3D11Texture2D** texture) const noexcept
{
    if (texture == nullptr) return;
    *texture = nullptr;
    std::lock_guard<std::mutex> lock(impl_->textureMutex);
    if (impl_->latestTexture)
    {
        impl_->latestTexture->AddRef();
        *texture = impl_->latestTexture.Get();
    }
}

bool WindowsGraphicsCapture::CopyLatestFrameTo(ID3D11Texture2D* destination) const noexcept
{
    if (destination == nullptr) return false;
    std::lock_guard<std::mutex> lock(impl_->textureMutex);
    if (!impl_->latestTexture || !impl_->context) return false;

    D3D11_TEXTURE2D_DESC sourceDesc{}, destinationDesc{};
    impl_->latestTexture->GetDesc(&sourceDesc);
    destination->GetDesc(&destinationDesc);
    if (sourceDesc.Width != destinationDesc.Width
        || sourceDesc.Height != destinationDesc.Height
        || sourceDesc.Format != destinationDesc.Format)
        return false;

    // Queue the GPU copy while holding the same lock used by FrameArrived.
    // The readback target therefore receives one complete latest frame rather
    // than racing the capture callback as it updates the shared texture.
    impl_->context->CopyResource(destination, impl_->latestTexture.Get());
    return true;
}
