#include "Error.h"
#include "Window.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <print>
#include <string>
#include <string_view>

static_assert(D3D12_SDK_VERSION == 621, "Agility SDK 1.621のヘッダーが使われていません");

// d3d12.dllは、EXEが公開するこの2つの値を見て、読み込むD3D12Core.dllを決める。
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

namespace
{
std::string ToUtf8(std::wstring_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
    return result;
}

std::string LoadedModulePath(const wchar_t* moduleName)
{
    const HMODULE module = GetModuleHandleW(moduleName);
    if (!module)
    {
        return "(読み込まれていません)";
    }
    std::array<wchar_t, 1024> path{};
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size())
    {
        return "(パスを取得できません)";
    }
    return ToUtf8({path.data(), length});
}

void PrintRuntime()
{
    std::println("_MSC_VER      : {}", _MSC_VER);
    std::println("_MSVC_LANG    : {}", _MSVC_LANG);
    std::println("Agility SDK   : 1.{}.x", D3D12SDKVersion);

    // 最後の引数がnullptrなので、デバイスは作られない。作成できるかだけを調べる。
    const HRESULT hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, __uuidof(ID3D12Device), nullptr);
    std::println("d3d12.dll     : {}", LoadedModulePath(L"d3d12.dll"));
    std::println("D3D12Core.dll : {}", LoadedModulePath(L"D3D12Core.dll"));
    ThrowIfFailed(hr, "D3D12CreateDevice");
    std::println("D3D12の初期化 : 可能 (HRESULT=0x{:08X})", static_cast<unsigned>(hr));
}

int RunFrames(Window& window)
{
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;

    // 描画の代わりに待つ時間。第9章で画面への提示を始めたら、この待ち方は置き換える。
    constexpr DWORD frameWait = 16;

    const Clock::time_point start = Clock::now();
    Clock::time_point previous = start;
    Clock::duration longest{};
    std::uint64_t frames = 0;
    int width = window.ClientWidth();
    int height = window.ClientHeight();

    while (window.PumpMessages())
    {
        if (window.IsMinimized())
        {
            window.WaitForMessages(INFINITE);
            previous = Clock::now();
            continue;
        }

        const Clock::time_point now = Clock::now();
        longest = std::max(longest, now - previous);
        previous = now;
        ++frames;

        if (width != window.ClientWidth() || height != window.ClientHeight())
        {
            width = window.ClientWidth();
            height = window.ClientHeight();
            std::println("描画領域      : {} x {} (フレーム {})", width, height, frames);
        }

        window.WaitForMessages(frameWait);
    }

    std::println("フレーム数    : {} ({:.1f}秒)", frames, Seconds(Clock::now() - start).count());
    std::println("最長の間隔    : {:.1f}ミリ秒", Seconds(longest).count() * 1000.0);
    return window.ExitCode();
}
} // namespace

int main()
{
    try
    {
        PrintRuntime();

        Window window(L"Renderer", 1280, 720);
        std::println("DPI認識       : {}", window.IsPerMonitorV2() ? "PerMonitorV2" : "PerMonitorV2ではない");
        std::println("DPI           : {} ({}%)", window.Dpi(), window.Dpi() * 100 / USER_DEFAULT_SCREEN_DPI);
        std::println("描画領域      : {} x {}", window.ClientWidth(), window.ClientHeight());
        return RunFrames(window);
    }
    catch (const std::exception& error)
    {
        std::println("{}", error.what());
        return EXIT_FAILURE;
    }
}
