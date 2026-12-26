#include "Window.h"

#include "Error.h"

namespace
{
constexpr wchar_t ClassName[] = L"RendererWindow";
} // namespace

Window::Window(const wchar_t* title, int width, int height)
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

    // 最後の引数は、WM_NCCREATEでWindowProcに届く。
    if (!CreateWindowExW(0, ClassName, title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, width, height,
                         nullptr, nullptr, instance, this))
    {
        ThrowLastError("CreateWindowExW");
    }
    ShowWindow(hwnd_, SW_SHOWDEFAULT);
}

Window::~Window()
{
    // 閉じるボタンで終わったときは、すでに破棄されていてnullptrになっている。
    if (hwnd_)
    {
        DestroyWindow(hwnd_);
    }
}

int Window::RunMessageLoop()
{
    MSG message{};
    for (;;)
    {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result == -1)
        {
            ThrowLastError("GetMessageW");
        }
        if (result == 0)
        {
            return static_cast<int>(message.wParam);
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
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
    case WM_DESTROY:
        PostQuitMessage(0);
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
