#include "Window.h"

#include "Error.h"

namespace
{
constexpr wchar_t ClassName[] = L"RendererWindow";
constexpr DWORD Style = WS_OVERLAPPEDWINDOW;
} // namespace

Window::Window(const wchar_t* title, int clientWidth, int clientHeight)
{
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const WNDCLASSEXW windowClass{
        .cbSize = sizeof(WNDCLASSEXW),
        .style = CS_HREDRAW | CS_VREDRAW,
        .lpfnWndProc = WindowProc,
        .hInstance = instance,
        .hCursor = LoadCursorW(nullptr, IDC_ARROW),
        .hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)),
        .lpszClassName = ClassName,
    };
    if (RegisterClassExW(&windowClass) == 0)
    {
        ThrowLastError("RegisterClassExW");
    }

    // どのモニターに出るかは作るまで分からない。非表示のまま作り、DPIを調べてから大きさを決める。
    // 最後の引数は、WM_NCCREATEでWindowProcに届く。
    if (!CreateWindowExW(0, ClassName, title, Style, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                         nullptr, nullptr, instance, this))
    {
        ThrowLastError("CreateWindowExW");
    }
    dpi_ = GetDpiForWindow(hwnd_);

    RECT frame{0, 0, clientWidth, clientHeight};
    if (!AdjustWindowRectExForDpi(&frame, Style, FALSE, 0, dpi_))
    {
        ThrowLastError("AdjustWindowRectExForDpi");
    }
    if (!SetWindowPos(hwnd_, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
    {
        ThrowLastError("SetWindowPos");
    }
    ShowWindow(hwnd_, SW_SHOWDEFAULT);
}

Window::~Window()
{
    // 閉じるボタンでは壊さず、ここで壊す。先に、このウィンドウを使うスワップチェーンを片付けるため。
    if (hwnd_)
    {
        DestroyWindow(hwnd_);
    }
}

bool Window::PumpMessages()
{
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
    {
        if (message.message == WM_QUIT)
        {
            exitCode_ = static_cast<int>(message.wParam);
            return false;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

void Window::WaitForMessages(DWORD timeout) const
{
    if (MsgWaitForMultipleObjectsEx(0, nullptr, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED)
    {
        ThrowLastError("MsgWaitForMultipleObjectsEx");
    }
}

bool Window::TakeKeyPress(unsigned char key)
{
    const bool pressed = pressed_[key];
    pressed_[key] = false;
    return pressed;
}

bool Window::IsPerMonitorV2() const
{
    return AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(hwnd_),
                                        DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
}

DWORD Window::RefreshRate() const
{
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode{.dmSize = sizeof(DEVMODEW)};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode))
    {
        ThrowError(E_FAIL, "EnumDisplaySettingsW", std::source_location::current());
    }
    return mode.dmDisplayFrequency;
}

LRESULT CALLBACK Window::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) noexcept
{
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* window = static_cast<Window*>(create->lpCreateParams);
        window->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    }

    // WM_NCCREATEより前に届くメッセージでは、まだnullptrになる。
    auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return window ? window->HandleMessage(message, wParam, lParam) : DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Window::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept
{
    switch (message)
    {
    case WM_SIZE:
        // 最小化すると0×0が届く。描画の大きさとしては使えないので、直前の値を残す。
        minimized_ = wParam == SIZE_MINIMIZED;
        if (!minimized_)
        {
            clientWidth_ = LOWORD(lParam);
            clientHeight_ = HIWORD(lParam);
        }
        return 0;

    case WM_KEYDOWN:
        // 30番のビットが1なら、押しっぱなしによる繰り返し。
        if (wParam < pressed_.size() && (lParam & (1 << 30)) == 0)
        {
            pressed_[wParam] = true;
            held_[wParam] = true;
        }
        return 0;

    case WM_KEYUP:
        if (wParam < held_.size())
        {
            held_[wParam] = false;
        }
        return 0;

    case WM_KILLFOCUS:
        held_.reset(); // ほかのウィンドウで離したキーは、ここへ届かない
        return 0;

    case WM_DPICHANGED:
    {
        dpi_ = HIWORD(wParam);
        const RECT& suggested = *reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, suggested.left, suggested.top, suggested.right - suggested.left,
                     suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    case WM_CLOSE:
        PostQuitMessage(0); // ループを抜けるだけ。破棄はデストラクターで行う
        return 0;

    case WM_NCDESTROY:
    {
        // このウィンドウに届く最後のメッセージ。以後はhwnd_を使わせない。
        const HWND hwnd = hwnd_;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}
