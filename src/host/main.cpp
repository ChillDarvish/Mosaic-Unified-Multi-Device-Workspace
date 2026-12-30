#include "d3d11_renderer.h"

#include <windows.h>

#include <cwchar>
#include <string>

namespace
{
    struct ApplicationState
    {
        D3D11Renderer renderer;
        bool rendererReady = false;
        bool fullscreen = false;
    };

    LRESULT CALLBACK WindowProcedure(
        HWND window,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        ApplicationState* state = reinterpret_cast<ApplicationState*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));

        if (message == WM_NCCREATE)
        {
            const auto* createInformation =
                reinterpret_cast<const CREATESTRUCTW*>(lParam);
            state = static_cast<ApplicationState*>(
                createInformation->lpCreateParams);

            SetWindowLongPtrW(
                window,
                GWLP_USERDATA,
                reinterpret_cast<LONG_PTR>(state));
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
}

int WINAPI wWinMain(
    HINSTANCE instance,
    HINSTANCE,
    PWSTR,
    int showCommand)
{
    ApplicationState state;
    state.fullscreen = std::wcsstr(GetCommandLineW(), L"--fullscreen") != nullptr;

    constexpr wchar_t WindowClassName[] = L"MosaicHostWindow";
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.hInstance = instance;
    windowClass.lpfnWndProc = WindowProcedure;
    windowClass.lpszClassName = WindowClassName;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);

    if (RegisterClassExW(&windowClass) == 0)
    {
        MessageBoxW(
            nullptr,
            L"Could not register the Mosaic Host window class.",
            L"Mosaic",
            MB_OK | MB_ICONERROR);
        return 1;
    }

    const DWORD windowStyle = state.fullscreen
        ? WS_POPUP
        : WS_OVERLAPPEDWINDOW;

    RECT windowRectangle{0, 0, 1280, 720};

    if (state.fullscreen)
    {
        windowRectangle.right = GetSystemMetrics(SM_CXSCREEN);
        windowRectangle.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    else
    {
        AdjustWindowRect(&windowRectangle, windowStyle, FALSE);
        const int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        const int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        const int windowWidth = windowRectangle.right - windowRectangle.left;
        const int windowHeight = windowRectangle.bottom - windowRectangle.top;
        OffsetRect(
            &windowRectangle,
            (screenWidth - windowWidth) / 2,
            (screenHeight - windowHeight) / 2);
    }

    HWND window = CreateWindowExW(
        0,
        WindowClassName,
        L"Mosaic Host - compositor prototype",
        windowStyle,
        windowRectangle.left,
        windowRectangle.top,
        windowRectangle.right - windowRectangle.left,
        windowRectangle.bottom - windowRectangle.top,
        nullptr,
        nullptr,
        instance,
        &state);

    if (window == nullptr)
    {
        MessageBoxW(
            nullptr,
            L"Could not create the Mosaic Host window.",
            L"Mosaic",
            MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(window, showCommand);
    UpdateWindow(window);

    std::wstring error;
    if (!state.renderer.Initialise(window, error))
    {
        MessageBoxW(
            window,
            error.c_str(),
            L"Mosaic - Direct3D initialisation failed",
            MB_OK | MB_ICONERROR);
        DestroyWindow(window);
        return 1;
    }

    state.rendererReady = true;

    MSG message{};
    for (;;)
    {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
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

        state.renderer.Render();
    }
}
