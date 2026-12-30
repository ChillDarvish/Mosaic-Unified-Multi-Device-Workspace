#include "d3d11_renderer.h"
#include "windows_graphics_capture.h"
#include "remote_server.h"

#include <windows.h>

#include <cwchar>
#include <cstdlib>
#include <cstdint>
#include <limits>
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
        RemoteServer remoteServer;
        bool rendererReady = false;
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

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE)
            {
                DestroyWindow(window);
                return 0;
            }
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
            L"--listen              Enable the unauthenticated LAN listener (trusted LAN only)\n"
            L"--port N              Listener port (default 47890; implies --listen)\n"
            L"--help                Show this message",
            L"Mosaic Host", MB_OK | MB_ICONINFORMATION);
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
    bool listenEnabled = false;
    std::uint16_t listenPort = 47890;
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
        else if (argument == L"--listen")
        {
            listenEnabled = true;
        }
        else if (argument == L"--port")
        {
            std::wstring value;
            if (!(arguments >> value))
            {
                ShowUsage();
                return 2;
            }

            wchar_t* end = nullptr;
            const unsigned long parsed = std::wcstoul(value.c_str(), &end, 10);
            if (end == value.c_str() || *end != L'\\0'
                || parsed == 0 || parsed > 65535)
            {
                ShowUsage();
                return 2;
            }

            listenPort = static_cast<std::uint16_t>(parsed);
            listenEnabled = true;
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

    if (listenEnabled && !state.remoteServer.Start(listenPort, error))
    {
        MessageBoxW(window, error.c_str(),
            L"Mosaic - Network listener failed", MB_OK | MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }

    MSG message{};
    std::uint64_t lastDisplayedFrameCount = 0;
    std::uint64_t lastAgedFrameNumber = 0;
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
                state.remoteServer.Stop();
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

        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> latestFrame;
        std::uint64_t latestFrameNumber = 0;
        std::int64_t latestFrameSystemTime = 0;
        state.capture.GetLatestFrame(latestFrame.GetAddressOf(),
            &latestFrameNumber, &latestFrameSystemTime);

        LARGE_INTEGER renderStart{};
        LARGE_INTEGER renderEnd{};
        QueryPerformanceCounter(&renderStart);

        // Sample age only when a new capture frame is first consumed. Repeatedly
        // measuring the same held frame would turn an idle desktop into a fake
        // "latency spike" even though no newer source image exists.
        if (latestFrameNumber != 0 && latestFrameNumber != lastAgedFrameNumber
            && latestFrameSystemTime > 0 && qpcFrequency.QuadPart > 0)
        {
            const double now100ns =
                static_cast<double>(renderStart.QuadPart) * 10000000.0
                / static_cast<double>(qpcFrequency.QuadPart);
            const double age100ns = now100ns
                - static_cast<double>(latestFrameSystemTime);
            if (age100ns >= 0.0)
            {
                const double frameAgeMs = age100ns / 10000.0;
                frameAgeMsTotal += frameAgeMs;
                ++frameAgeSampleCount;
                if (frameAgeMs > frameAgeMsMaximum)
                    frameAgeMsMaximum = frameAgeMs;
            }
            lastAgedFrameNumber = latestFrameNumber;
        }

        state.renderer.Render(latestFrame.Get(), singleSource);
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
                << state.capture.MaximumCallbackFrameAgeMs() << L" ms (session) | frame age DWM->render avg/max ";
            if (frameAgeSampleCount == 0)
            {
                title << L"n/a";
            }
            else
            {
                title << frameAgeMsTotal / static_cast<double>(frameAgeSampleCount)
                    << L"/" << frameAgeMsMaximum;
            }
            title << L" ms (new frames, last 1s) | render+present avg/max "
                << renderAverageMs << L"/" << renderMaximumMs << L" ms (last 1s)";
            if (listenEnabled)
                title << L" | Network: " << state.remoteServer.Status();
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
