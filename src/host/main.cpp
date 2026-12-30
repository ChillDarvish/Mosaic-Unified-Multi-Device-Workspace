#include "d3d11_renderer.h"
#include "windows_graphics_capture.h"
#include "network_server.h"

#include <windows.h>
#include <windowsx.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cwchar>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <limits>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    struct Monitor
    {
        RECT bounds{};
        HMONITOR handle = nullptr;
        std::wstring deviceName;
        bool primary = false;
    };

    struct ApplicationState
    {
        D3D11Renderer renderer;
        WindowsGraphicsCapture capture;
        bool rendererReady = false;
        HostNetworkServer* networkServer = nullptr;
        bool remoteControl = false;
    };

    BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM userData)
    {
        auto* monitors = reinterpret_cast<std::vector<Monitor>*>(userData);
        MONITORINFOEXW information{};
        information.cbSize = sizeof(information);

        if (!GetMonitorInfoW(monitor, reinterpret_cast<LPMONITORINFO>(&information)))
        {
            return TRUE;
        }

        Monitor entry;
        entry.bounds = information.rcMonitor;
        entry.handle = monitor;
        entry.deviceName = information.szDevice;
        entry.primary = (information.dwFlags & MONITORINFOF_PRIMARY) != 0;
        monitors->push_back(entry);
        return TRUE;
    }

    std::vector<Monitor> EnumerateMonitors()
    {
        std::vector<Monitor> monitors;
        EnumDisplayMonitors(nullptr, nullptr, CollectMonitor,
            reinterpret_cast<LPARAM>(&monitors));
        return monitors;
    }

    std::wstring FormatMonitorList(const std::vector<Monitor>& monitors)
    {
        std::wstring description = L"Connected displays (zero-based index):\n\n";
        for (std::size_t index = 0; index < monitors.size(); ++index)
        {
            const Monitor& monitor = monitors[index];
            const LONG width = monitor.bounds.right - monitor.bounds.left;
            const LONG height = monitor.bounds.bottom - monitor.bounds.top;

            description += std::to_wstring(index) + L": " + monitor.deviceName
                + L"  " + std::to_wstring(width) + L" x "
                + std::to_wstring(height);

            if (monitor.primary)
            {
                description += L"  (Primary)";
            }
            description += L"\n";
        }

        description += L"\nLaunch with --display N to use a display (full-screen by default).";
        return description;
    }

    LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        ApplicationState* state = reinterpret_cast<ApplicationState*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));

        if (message == WM_NCCREATE)
        {
            const auto* createInformation = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            state = static_cast<ApplicationState*>(createInformation->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        }

        switch (message)
        {
        case WM_SIZE:
            if (state != nullptr && state->rendererReady)
            {
                const UINT width = LOWORD(lParam);
                const UINT height = HIWORD(lParam);
                if (width != 0 && height != 0)
                {
                    state->renderer.Resize(width, height);
                }
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_HOTKEY:
            if (wParam == 1)
            {
                if (state != nullptr && state->remoteControl && state->networkServer != nullptr)
                {
                    for (const std::uint16_t key : { static_cast<std::uint16_t>(VK_CONTROL), static_cast<std::uint16_t>(VK_MENU) })
                    {
                        mosaic::protocol::InputEvent release{};
                        release.kind = mosaic::protocol::InputKind::Key;
                        release.action = mosaic::protocol::InputAction::Up;
                        release.code = key;
                        state->networkServer->QueueInputEvent(release);
                    }
                    state->remoteControl = false;
                }
                // Ctrl+Alt+M is a system-wide escape hatch: minimise Mosaic
                // to expose the real Host desktop, then press it again to return.
                if (IsIconic(window))
                {
                    ShowWindow(window, SW_RESTORE);
                    SetForegroundWindow(window);
                }
                else
                {
                    ShowWindow(window, SW_MINIMIZE);
                }
                return 0;
            }
            break;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (wParam == VK_F8 && state != nullptr)
            {
                state->remoteControl = !state->remoteControl;
                SetWindowTextW(window, state->remoteControl
                    ? L"Mosaic | REMOTE CONTROL ACTIVE (F8 to release; Ctrl+Alt+M to minimise)"
                    : L"Mosaic | Local Host control");
                return 0;
            }
            if (state != nullptr && state->remoteControl && state->networkServer != nullptr
                && wParam != VK_ESCAPE && wParam != VK_F8
                && !((GetAsyncKeyState(VK_CONTROL) & 0x8000)
                    && (GetAsyncKeyState(VK_MENU) & 0x8000) && wParam == 'M'))
            {
                mosaic::protocol::InputEvent event{};
                event.kind = mosaic::protocol::InputKind::Key;
                event.action = mosaic::protocol::InputAction::Down;
                event.code = static_cast<std::uint16_t>(wParam);
                state->networkServer->QueueInputEvent(event);
                return 0;
            }
            if (wParam == VK_ESCAPE)
            {
                DestroyWindow(window);
                return 0;
            }
            break;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (state != nullptr && state->remoteControl && state->networkServer != nullptr
                && wParam != VK_F8 && wParam != VK_ESCAPE)
            {
                mosaic::protocol::InputEvent event{};
                event.kind = mosaic::protocol::InputKind::Key;
                event.action = mosaic::protocol::InputAction::Up;
                event.code = static_cast<std::uint16_t>(wParam);
                state->networkServer->QueueInputEvent(event);
                return 0;
            }
            break;

        case WM_SYSCHAR:
            if (state != nullptr && state->remoteControl) return 0;
            break;

        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MOUSEWHEEL:
            if (state != nullptr && state->remoteControl && state->networkServer != nullptr)
            {
                RECT client{};
                GetClientRect(window, &client);
                const float width = static_cast<float>(client.right - client.left);
                const float height = static_cast<float>(client.bottom - client.top);
                const float left = width * 0.36f, top = height * 0.04f;
                const float regionWidth = width * 0.62f, regionHeight = height * 0.62f;
                const int px = message == WM_MOUSEWHEEL ? GET_X_LPARAM(lParam) : GET_X_LPARAM(lParam);
                const int py = message == WM_MOUSEWHEEL ? GET_Y_LPARAM(lParam) : GET_Y_LPARAM(lParam);
                POINT point{px, py};
                if (message == WM_MOUSEWHEEL) ScreenToClient(window, &point);
                const bool inside = point.x >= left && point.x < left + regionWidth
                    && point.y >= top && point.y < top + regionHeight;
                const bool captured = GetCapture() == window;
                if (message == WM_MOUSEMOVE)
                {
                    if (inside || captured)
                    {
                        mosaic::protocol::InputEvent event{};
                        event.kind = mosaic::protocol::InputKind::MouseMove;
                        event.x = static_cast<std::uint16_t>(std::clamp((point.x - left) / regionWidth, 0.0f, 1.0f) * 65535.0f);
                        event.y = static_cast<std::uint16_t>(std::clamp((point.y - top) / regionHeight, 0.0f, 1.0f) * 65535.0f);
                        state->networkServer->QueueInputEvent(event);
                    }
                    return 0;
                }
                if (message == WM_MOUSEWHEEL || inside || (captured
                    && (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP)))
                {
                    mosaic::protocol::InputEvent event{};
                    if (message == WM_MOUSEWHEEL)
                    {
                        event.kind = mosaic::protocol::InputKind::MouseWheel;
                        event.value = GET_WHEEL_DELTA_WPARAM(wParam);
                    }
                    else
                    {
                        event.kind = mosaic::protocol::InputKind::MouseButton;
                        event.action = (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN)
                            ? mosaic::protocol::InputAction::Down : mosaic::protocol::InputAction::Up;
                        event.code = (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP) ? 1
                            : (message == WM_RBUTTONDOWN || message == WM_RBUTTONUP) ? 2 : 3;
                        event.x = static_cast<std::uint16_t>(std::clamp((point.x - left) / regionWidth, 0.0f, 1.0f) * 65535.0f);
                        event.y = static_cast<std::uint16_t>(std::clamp((point.y - top) / regionHeight, 0.0f, 1.0f) * 65535.0f);
                    }
                    state->networkServer->QueueInputEvent(event);
                    if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN)
                        SetCapture(window);
                    if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_MBUTTONUP)
                        ReleaseCapture();
                    return 0;
                }
                if (!inside && !captured && message != WM_MOUSEMOVE) state->remoteControl = false;
            }
            break;

        case WM_KILLFOCUS:
            if (state != nullptr) state->remoteControl = false;
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }

    void ShowUsage()
    {
        MessageBoxW(nullptr,
            L"Mosaic Host options:\n\n"
            L"--list-displays       List connected displays\n"
            L"--display N           Select a zero-based display index\n"
            L"--fullscreen          Cover the selected display (default)\n"
            L"--windowed            Open a resizable preview window\n"
            L"--single-source       Fill the output with the captured desktop (quality test)\n"
            L"\nRuntime: Ctrl+Alt+M minimises/restores Mosaic to access the Host desktop.\n"
            L"Escape exits Mosaic.\n"
            L"--help                Show this message",
            L"Mosaic Host", MB_OK | MB_ICONINFORMATION);
    }

    bool DecodeMjpegTexture(ID3D11Device* device, IWICImagingFactory* factory,
        const std::vector<std::byte>& jpeg,
        const mosaic::protocol::VideoFrameDescriptor& descriptor,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output,
        std::string& error)
    {
        if (!device || !factory || jpeg.empty()
            || descriptor.codec != mosaic::protocol::VideoCodec::Mjpeg)
            return false;

        Microsoft::WRL::ComPtr<IStream> stream;
        HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, stream.GetAddressOf());
        if (FAILED(hr)) { error = "Could not allocate JPEG decode stream."; return false; }
        ULONG written = 0;
        hr = stream->Write(jpeg.data(), static_cast<ULONG>(jpeg.size()), &written);
        if (FAILED(hr) || written != jpeg.size())
        { error = "Could not copy JPEG data into the decoder stream."; return false; }
        LARGE_INTEGER beginning{};
        stream->Seek(beginning, STREAM_SEEK_SET, nullptr);

        Microsoft::WRL::ComPtr<IWICBitmapDecoder> decoder;
        hr = factory->CreateDecoderFromStream(stream.Get(), nullptr,
            WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf());
        if (FAILED(hr)) { error = "Host could not decode the Agent JPEG frame."; return false; }
        Microsoft::WRL::ComPtr<IWICBitmapFrameDecode> frame;
        hr = decoder->GetFrame(0, frame.GetAddressOf());
        if (FAILED(hr)) { error = "Host could not read the decoded JPEG frame."; return false; }

        UINT width = 0, height = 0;
        hr = frame->GetSize(&width, &height);
        if (FAILED(hr) || width != descriptor.width || height != descriptor.height
            || width == 0 || height == 0)
        { error = "Decoded JPEG dimensions do not match the VideoFrame descriptor."; return false; }

        Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
        hr = factory->CreateFormatConverter(converter.GetAddressOf());
        if (FAILED(hr)) { error = "Could not create Host JPEG pixel converter."; return false; }
        hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
        if (FAILED(hr)) { error = "Could not convert Agent JPEG to BGRA pixels."; return false; }

        const std::uint64_t stride64 = static_cast<std::uint64_t>(width) * 4;
        const std::uint64_t size64 = stride64 * height;
        if (stride64 > UINT_MAX || size64 > UINT_MAX)
        { error = "Decoded Agent frame is too large for this Host."; return false; }
        std::vector<BYTE> pixels(static_cast<std::size_t>(size64));
        hr = converter->CopyPixels(nullptr, static_cast<UINT>(stride64),
            static_cast<UINT>(size64), pixels.data());
        if (FAILED(hr)) { error = "Could not copy decoded Agent pixels."; return false; }

        D3D11_TEXTURE2D_DESC textureDesc{};
        textureDesc.Width = width;
        textureDesc.Height = height;
        textureDesc.MipLevels = 1;
        textureDesc.ArraySize = 1;
        textureDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        textureDesc.SampleDesc.Count = 1;
        textureDesc.Usage = D3D11_USAGE_DEFAULT;
        textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initialData{};
        initialData.pSysMem = pixels.data();
        initialData.SysMemPitch = static_cast<UINT>(stride64);
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        hr = device->CreateTexture2D(&textureDesc, &initialData, texture.GetAddressOf());
        if (FAILED(hr)) { error = "Could not upload decoded Agent frame to Direct3D."; return false; }
        hr = device->CreateShaderResourceView(texture.Get(), nullptr, output.ReleaseAndGetAddressOf());
        if (FAILED(hr)) { error = "Could not create the remote frame shader view."; return false; }
        return true;
    }

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int showCommand)
{
    // Establish per-monitor DPI awareness before querying monitor bounds or creating
    // the Host window. Without this, Windows may virtualise the 1920x1080 display
    // into smaller logical coordinates (for example, 1280x720 at 150% scaling),
    // causing the swap chain to render below the display's native resolution.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
        && GetLastError() != ERROR_ACCESS_DENIED)
    {
        MessageBoxW(nullptr,
            L"Mosaic could not enable per-monitor DPI awareness.",
            L"Mosaic - Display initialisation failed", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Mosaic is a TV compositor, so the selected display is the default canvas.
    bool fullscreen = true;
    bool singleSource = false;
    bool listDisplays = false;
    bool displaySpecified = false;
    std::size_t requestedDisplay = 0;

    std::wistringstream arguments(commandLine != nullptr ? commandLine : L"");
    std::wstring argument;

    while (arguments >> argument)
    {
        if (argument == L"--fullscreen")
        {
            fullscreen = true;
        }
        else if (argument == L"--windowed")
        {
            fullscreen = false;
        }
        else if (argument == L"--single-source")
        {
            singleSource = true;
        }
        else if (argument == L"--list-displays")
        {
            listDisplays = true;
        }
        else if (argument == L"--display")
        {
            std::wstring value;
            if (!(arguments >> value))
            {
                ShowUsage();
                return 2;
            }

            wchar_t* end = nullptr;
            const unsigned long parsed = std::wcstoul(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != L'\0'
                || parsed > std::numeric_limits<std::size_t>::max())
            {
                ShowUsage();
                return 2;
            }

            requestedDisplay = static_cast<std::size_t>(parsed);
            displaySpecified = true;
        }
        else if (argument == L"--help" || argument == L"-h")
        {
            ShowUsage();
            return 0;
        }
        else
        {
            ShowUsage();
            return 2;
        }
    }

    const std::vector<Monitor> monitors = EnumerateMonitors();
    if (monitors.empty())
    {
        MessageBoxW(nullptr, L"Mosaic could not enumerate any connected displays.",
            L"Mosaic", MB_OK | MB_ICONERROR);
        return 1;
    }

    if (listDisplays)
    {
        const std::wstring description = FormatMonitorList(monitors);
        MessageBoxW(nullptr, description.c_str(), L"Mosaic - Connected displays",
            MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    std::size_t selectedDisplay = 0;
    if (displaySpecified)
    {
        if (requestedDisplay >= monitors.size())
        {
            MessageBoxW(nullptr,
                L"Display index is out of range. Use --list-displays to see valid indices.",
                L"Mosaic - Invalid display", MB_OK | MB_ICONERROR);
            return 2;
        }
        selectedDisplay = requestedDisplay;
    }
    else
    {
        for (std::size_t index = 0; index < monitors.size(); ++index)
        {
            if (monitors[index].primary)
            {
                selectedDisplay = index;
                break;
            }
        }
    }

    const Monitor& targetMonitor = monitors[selectedDisplay];

    constexpr wchar_t WindowClassName[] = L"MosaicHostWindow";
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.hInstance = instance;
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.lpszClassName = WindowClassName;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);

    if (RegisterClassExW(&windowClass) == 0)
    {
        MessageBoxW(nullptr, L"Could not register the Mosaic Host window class.",
            L"Mosaic", MB_OK | MB_ICONERROR);
        return 1;
    }

    const DWORD windowStyle = fullscreen ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    RECT windowRectangle{};

    if (fullscreen)
    {
        windowRectangle = targetMonitor.bounds;
    }
    else
    {
        windowRectangle.right = 1280;
        windowRectangle.bottom = 720;
        AdjustWindowRect(&windowRectangle, windowStyle, FALSE);

        const int windowWidth = windowRectangle.right - windowRectangle.left;
        const int windowHeight = windowRectangle.bottom - windowRectangle.top;
        const int monitorWidth = targetMonitor.bounds.right - targetMonitor.bounds.left;
        const int monitorHeight = targetMonitor.bounds.bottom - targetMonitor.bounds.top;

        OffsetRect(&windowRectangle,
            targetMonitor.bounds.left + (monitorWidth - windowWidth) / 2,
            targetMonitor.bounds.top + (monitorHeight - windowHeight) / 2);
    }

    ApplicationState state;
    HWND window = CreateWindowExW(
        0, WindowClassName, L"Mosaic Host - compositor prototype", windowStyle,
        windowRectangle.left, windowRectangle.top,
        windowRectangle.right - windowRectangle.left,
        windowRectangle.bottom - windowRectangle.top,
        nullptr, nullptr, instance, &state);

    if (window == nullptr)
    {
        MessageBoxW(nullptr, L"Could not create the Mosaic Host window.",
            L"Mosaic", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Keep a global shortcut available even while Mosaic is full-screen or
    // minimised, so the Host desktop is never trapped behind the compositor.
    if (!RegisterHotKey(window, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'M'))
        MessageBoxW(window, L"Could not register Ctrl+Alt+M. Escape still exits Mosaic.",
            L"Mosaic keyboard shortcut", MB_OK | MB_ICONWARNING);

    ShowWindow(window, showCommand);
    UpdateWindow(window);

    std::wstring error;
    if (!state.renderer.Initialise(window, error))
    {
        MessageBoxW(window, error.c_str(),
            L"Mosaic - Direct3D initialisation failed", MB_OK | MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }

    state.rendererReady = true;

    if (!state.capture.Start(window, targetMonitor.handle, state.renderer.GetDevice(), state.renderer.GetContext(), error))
    {
        MessageBoxW(window, error.c_str(),
            L"Mosaic - Desktop capture failed", MB_OK | MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }

    HostNetworkServer networkServer;
    state.networkServer = &networkServer;
    std::string networkError;
    if (!networkServer.Start(47832, networkError))
        MessageBoxA(window, networkError.c_str(), "Mosaic network listener unavailable", MB_OK | MB_ICONWARNING);

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Microsoft::WRL::ComPtr<IWICImagingFactory> wicFactory;
    if (SUCCEEDED(comResult))
    {
        const HRESULT wicResult = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
            CLSCTX_INPROC_SERVER, IID_PPV_ARGS(wicFactory.GetAddressOf()));
        if (FAILED(wicResult))
            OutputDebugStringW(L"Mosaic Host: WIC decoder initialisation failed.\\n");
    }
    else
    {
        OutputDebugStringW(L"Mosaic Host: COM initialisation failed; remote JPEG decoding disabled.\\n");
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> remoteFrame;
    std::uint64_t remoteFrameGeneration = 0;
    std::vector<std::byte> encodedRemoteFrame;
    std::string decodeError;

    MSG message{};
    std::uint64_t lastDisplayedFrameCount = 0;
    ULONGLONG lastTitleUpdate = 0;
    LARGE_INTEGER qpcFrequency{};
    QueryPerformanceFrequency(&qpcFrequency);
    std::uint64_t renderTicksTotal = 0;
    std::uint64_t renderCount = 0;
    std::uint64_t renderTicksMaximum = 0;
    double frameAgeMsTotal = 0.0;
    std::uint64_t frameAgeSampleCount = 0;
    double frameAgeMsMaximum = 0.0;
    for (;;)
    {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                UnregisterHotKey(window, 1);
                networkServer.Stop();
                remoteFrame.Reset();
                wicFactory.Reset();
                if (SUCCEEDED(comResult)) CoUninitialize();
                return static_cast<int>(message.wParam);
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (IsIconic(window))
        {
            Sleep(50);
            continue;
        }

        // Wait before capturing/rendering the next frame. The flip-model swap
        // chain is configured for a one-frame maximum queue to minimise latency.
        if (!state.renderer.WaitForFrame())
            continue;

        mosaic::protocol::VideoFrameDescriptor remoteDescriptor{};
        if (networkServer.GetLatestVideoFrame(encodedRemoteFrame, remoteDescriptor,
            remoteFrameGeneration))
        {
            decodeError.clear();
            if (DecodeMjpegTexture(state.renderer.GetDevice(), wicFactory.Get(),
                encodedRemoteFrame, remoteDescriptor, remoteFrame, decodeError))
            {
                // The latest complete frame replaces the previous texture; no
                // queue of stale remote frames is retained by the compositor.
            }
            else if (!decodeError.empty())
            {
                OutputDebugStringA(decodeError.c_str());
                OutputDebugStringA("\\n");
            }
        }

        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> latestFrame;
        state.capture.GetLatestFrame(latestFrame.GetAddressOf());

        LARGE_INTEGER renderStart{};
        LARGE_INTEGER renderEnd{};
        QueryPerformanceCounter(&renderStart);
        const double frameAgeMs = state.capture.LatestFrameAgeMs();
        if (frameAgeMs >= 0.0)
        {
            frameAgeMsTotal += frameAgeMs;
            ++frameAgeSampleCount;
            if (frameAgeMs > frameAgeMsMaximum) frameAgeMsMaximum = frameAgeMs;
        }
        state.renderer.Render(latestFrame.Get(), singleSource, remoteFrame.Get());
        QueryPerformanceCounter(&renderEnd);
        if (renderEnd.QuadPart >= renderStart.QuadPart)
        {
            const auto elapsed = static_cast<std::uint64_t>(renderEnd.QuadPart - renderStart.QuadPart);
            renderTicksTotal += elapsed;
            ++renderCount;
            if (elapsed > renderTicksMaximum) renderTicksMaximum = elapsed;
        }

        const ULONGLONG now = GetTickCount64();
        if (now - lastTitleUpdate >= 1000)
        {
            const std::uint64_t frameCount = state.capture.FramesReceived();
            const auto framesThisSecond = frameCount - lastDisplayedFrameCount;
            const double frequency = static_cast<double>(qpcFrequency.QuadPart);
            const double renderAverageMs = renderCount == 0 || frequency <= 0.0 ? 0.0
                : static_cast<double>(renderTicksTotal) * 1000.0
                    / (frequency * static_cast<double>(renderCount));
            const double renderMaximumMs = frequency <= 0.0 ? 0.0
                : static_cast<double>(renderTicksMaximum) * 1000.0 / frequency;

            std::wostringstream title;
            title.setf(std::ios::fixed);
            title.precision(1);
            title << L"Mosaic | source " << state.capture.FrameWidth() << L"x"
                << state.capture.FrameHeight() << L" -> output "
                << state.renderer.OutputWidth() << L"x" << state.renderer.OutputHeight()
                << L" | Capture " << framesThisSecond
                << L" FPS (last 1s) | callback avg/max "
                << state.capture.AverageCallbackMs() << L"/"
                << state.capture.MaximumCallbackMs() << L" ms (session) | frame interval "
                << state.capture.AverageFrameIntervalMs() << L"/"
                << state.capture.MaximumFrameIntervalMs() << L" ms avg/max (source timestamps, session) | frame age DWM->callback avg/max "
                << state.capture.AverageCallbackFrameAgeMs() << L"/"
                << state.capture.MaximumCallbackFrameAgeMs() << L" ms (session) | frame age DWM->render avg/max "
                << (frameAgeSampleCount == 0 ? 0.0 : frameAgeMsTotal / static_cast<double>(frameAgeSampleCount))
                << L"/" << frameAgeMsMaximum << L" ms (last 1s) | render+present avg/max "
                << renderAverageMs << L"/" << renderMaximumMs << L" ms (last 1s) | Agent "
                << (networkServer.IsConnected() ? L"connected" : L"waiting on TCP 47832");
            SetWindowTextW(window, title.str().c_str());

            lastDisplayedFrameCount = frameCount;
            renderTicksTotal = 0;
            renderCount = 0;
            renderTicksMaximum = 0;
            frameAgeMsTotal = 0.0;
            frameAgeSampleCount = 0;
            frameAgeMsMaximum = 0.0;
            lastTitleUpdate = now;
        }
    }
}
