#pragma once

#include <windows.h>

class Window
{
public:
    Window(const wchar_t* title, int width, int height);
    ~Window();

    // ウィンドウプロシージャがこのオブジェクトのアドレスを覚えるので、複製も移動も禁止する。
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // WM_QUITを受け取るまで戻らない。戻り値はプロセスの終了コード。
    int RunMessageLoop();

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) noexcept;
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept;

    HWND hwnd_ = nullptr;
};
