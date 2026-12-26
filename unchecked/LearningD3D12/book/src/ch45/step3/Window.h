#pragma once

#include <windows.h>

#include <bitset>
#include <string>

class Window
{
public:
    // 大きさは、枠を除いた描画領域（クライアント領域）の物理ピクセル数。
    Window(const wchar_t* title, int clientWidth, int clientHeight);
    ~Window();

    // ウィンドウプロシージャがこのオブジェクトのアドレスを覚えるので、複製も移動も禁止する。
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // たまっているメッセージをすべて処理して、すぐに戻る。終了を頼まれていたらfalseを返す。
    bool PumpMessages();

    // メッセージが届くか、指定した時間（ミリ秒）が過ぎるまで眠る。
    void WaitForMessages(DWORD timeout) const;

    // キーが新しく押されていたら、1度だけtrueを返す。keyは仮想キーコード。
    bool TakeKeyPress(unsigned char key);

    // キーが、いま押されているか。
    bool IsKeyDown(unsigned char key) const { return held_[key]; }

    // 右ボタンを押している間の、マウスの移動量。読むと0に戻る。
    POINT TakeMouseMovement();

    void SetTitle(const std::wstring& title) const { SetWindowTextW(hwnd_, title.c_str()); }

    int ClientWidth() const { return clientWidth_; }
    int ClientHeight() const { return clientHeight_; }
    bool IsMinimized() const { return minimized_; }
    int ExitCode() const { return exitCode_; }
    UINT Dpi() const { return dpi_; }
    bool IsPerMonitorV2() const;
    HWND Handle() const { return hwnd_; }

    // ウィンドウがあるモニターの、1秒あたりの更新回数。小数は切り捨てられる。
    DWORD RefreshRate() const;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) noexcept;
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) noexcept;

    HWND hwnd_ = nullptr;
    int clientWidth_ = 0;
    int clientHeight_ = 0;
    bool minimized_ = false;
    int exitCode_ = 0;
    UINT dpi_ = USER_DEFAULT_SCREEN_DPI;
    std::bitset<256> pressed_; // 新しく押された
    std::bitset<256> held_;    // 押されている
    bool looking_ = false;     // 右ボタンを押して、見回している
    POINT movement_{};
    POINT cursor_{}; // 見回す前の、カーソルの位置
};
