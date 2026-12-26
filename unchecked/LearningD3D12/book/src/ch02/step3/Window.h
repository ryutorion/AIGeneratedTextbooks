#pragma once

#include <windows.h>

class Window
{
public:
    // 大きさは、枠を除いた描画領域（クライアント領域）の物理ピクセル数。
    Window(const wchar_t* title, int clientWidth, int clientHeight);
    ~Window();

    // ウィンドウプロシージャがこのオブジェクトのアドレスを覚えるので、複製も移動も禁止する。
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // WM_QUITを受け取るまで戻らない。戻り値はプロセスの終了コード。
    int RunMessageLoop();

    int ClientWidth() const { return clientWidth_; }
    int ClientHeight() const { return clientHeight_; }
    UINT Dpi() const { return dpi_; }
    bool IsPerMonitorV2() const;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) noexcept;
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept;

    HWND hwnd_ = nullptr;
    int clientWidth_ = 0;
    int clientHeight_ = 0;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
};
