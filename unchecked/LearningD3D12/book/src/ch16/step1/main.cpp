#include "Barrier.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "ComputeTest.h"
#include "DebugLayer.h"
#include "Device.h"
#include "Error.h"
#include "FrameRing.h"
#include "LinearMath.h"
#include "Log.h"
#include "Shape.h"
#include "SwapChain.h"
#include "Text.h"
#include "Window.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <numbers>
#include <string>

static_assert(D3D12_SDK_VERSION == 621, "Agility SDK 1.621のヘッダーが使われていません");

// d3d12.dllは、EXEが公開するこの2つの値を見て、読み込むD3D12Core.dllを決める。
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

namespace
{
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
    Log("_MSC_VER      : {}", _MSC_VER);
    Log("_MSVC_LANG    : {}", _MSVC_LANG);
    Log("Agility SDK   : 1.{}.x", D3D12SDKVersion);

    Log("d3d12.dll     : {}", LoadedModulePath(L"d3d12.dll"));
    Log("D3D12Core.dll : {}", LoadedModulePath(L"D3D12Core.dll"));
    Log("デバッグ層    : {}", UseDebugLayer ? LoadedModulePath(L"D3D12SDKLayers.dll") : "無効");
    Log("GPU側の検証   : {}", UseDebugLayer && UseGpuValidation ? "有効" : "無効");
}

// 1フレーム分の描画を記録する。
void RecordFrame(ID3D12GraphicsCommandList10* list, const SwapChain& swapChain, const Shape& shape, float seconds)
{
    constexpr std::array<float, 4> color{0.10f, 0.25f, 0.45f, 1.0f}; // 赤、緑、青、不透明度

    const D3D12_CPU_DESCRIPTOR_HANDLE target = swapChain.CurrentRenderTarget();
    const D3D12_VIEWPORT viewport{
        .Width = static_cast<float>(swapChain.Width()),
        .Height = static_cast<float>(swapChain.Height()),
        .MinDepth = 0.0f,
        .MaxDepth = 1.0f,
    };
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(swapChain.Width()), static_cast<LONG>(swapChain.Height())};

    TextureBarrier(list, swapChain.CurrentBuffer(), Presentation, RenderTarget);
    list->ClearRenderTargetView(target, color.data(), 0, nullptr);

    // これらの設定は、コマンドリストを始めるたびに消える。毎フレーム指定する。
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);

    // 縮めて、自分で回り、中心から離し、4秒で1周させる。最後に縦横比を合わせる。
    const float turn = 2.0f * std::numbers::pi_v<float>;
    shape.Draw(list, {.transform = Scaling({0.25f, 0.25f, 1.0f}) * RotationZ(-seconds * turn / 2.0f) *
                                   Translation({0.5f, 0.0f, 0.0f}) * RotationZ(seconds * turn / 4.0f) *
                                   Scaling({viewport.Height / viewport.Width, 1.0f, 1.0f})});

    TextureBarrier(list, swapChain.CurrentBuffer(), RenderTarget, Presentation);
}

int RunFrames(FrameRing& ring, Window& window, SwapChain& swapChain, const Shape& shape)
{
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;

    const Clock::time_point start = Clock::now();
    Clock::time_point previous = start;
    Clock::duration longest{};
    Clock::duration endTotal{};
    Clock::duration waitTotal{};
    std::uint64_t frames = 0;

    swapChain.WaitForPresentSlot(); // 最初のフレームの分
    while (window.PumpMessages())
    {
        if (window.IsMinimized())
        {
            window.WaitForMessages(INFINITE);
            previous = Clock::now();
            continue;
        }

        if (window.TakeKeyPress('V'))
        {
            swapChain.SetVerticalSync(!swapChain.VerticalSync());
            Log("垂直同期      : {} (フレーム {})", swapChain.VerticalSync() ? "有効" : "無効", frames);
        }

        // ウィンドウを極端に縮めると、高さが0になることがある。バックバッファーは1以上にする。
        const UINT width = static_cast<UINT>(std::max(window.ClientWidth(), 1));
        const UINT height = static_cast<UINT>(std::max(window.ClientHeight(), 1));
        if (width != swapChain.Width() || height != swapChain.Height())
        {
            swapChain.Resize(width, height);
            Log("描画領域      : {} x {} (フレーム {})", width, height, frames);
        }

        const Clock::time_point now = Clock::now();
        longest = std::max(longest, now - previous);
        previous = now;
        ++frames;

        if (frames <= 5)
        {
            Log("フレーム{}     : 枠{}番、バックバッファー{}番", frames, ring.CurrentIndex(), swapChain.CurrentIndex());
        }

        RecordFrame(ring.BeginFrame(), swapChain, shape, std::chrono::duration<float>(now - start).count());
        const Clock::time_point ending = Clock::now();
        ring.EndFrame(swapChain);

        // 提示の列と枠の両方が空くのを待ってから、ループの先頭に戻って入力を読む。
        const Clock::time_point waiting = Clock::now();
        swapChain.WaitForPresentSlot();
        ring.WaitForFreeSlot();
        endTotal += waiting - ending;
        waitTotal += Clock::now() - waiting;
    }

    Log("フレーム数    : {} ({:.1f}秒)", frames, Seconds(Clock::now() - start).count());
    Log("最長の間隔    : {:.1f}ミリ秒", Seconds(longest).count() * 1000.0);
    if (frames > 0)
    {
        const auto average = [frames](Clock::duration total)
        { return Seconds(total).count() * 1000.0 / static_cast<double>(frames); };
        Log("平均の間隔    : {:.2f}ミリ秒 (EndFrameの中 {:.2f}、空きを待つ {:.2f})", average(Clock::now() - start),
            average(endTotal), average(waitTotal));
    }
    return window.ExitCode();
}
} // namespace

int main()
{
    try
    {
        // 宣言と逆の順に壊れる。GPUを使うオブジェクトは、Deviceより後に宣言する。
        const Device device;
        PrintRuntime();

        CommandQueue queue(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Main Queue");
        CommandContext commands(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Main List");
        commands.Begin(); // まだ何も記録しない
        const UINT64 first = queue.Execute(commands.End());
        queue.Wait(first);
        Log("最初の仕事    : GPUが{}番まで完了", first);

        ComputeNumbers(device, queue, commands);
        ShowLanes(device, queue, commands);

        Window window(L"Renderer", 1280, 720);
        Log("DPI認識       : {}", window.IsPerMonitorV2() ? "PerMonitorV2" : "PerMonitorV2ではない");
        Log("DPI           : {} ({}%)", window.Dpi(), window.Dpi() * 100 / USER_DEFAULT_SCREEN_DPI);
        Log("描画領域      : {} x {}", window.ClientWidth(), window.ClientHeight());
        Log("画面の更新    : 毎秒{}回", window.RefreshRate());

        SwapChain swapChain(device, queue, window);
        Log("スワップチェーン: バックバッファー{}枚、最初は{}番", SwapChain::BufferCount, swapChain.CurrentIndex());
        Log("ティアリング  : {}", swapChain.TearingSupported() ? "対応 (Vキーで垂直同期を切り替え)" : "非対応");
        const Shape shape(device, queue, commands, SwapChain::Format);

        FrameRing ring(device, queue);
        Log("フレームの枠  : {}個", FrameRing::Count);
        return RunFrames(ring, window, swapChain, shape);
    }
    catch (const std::exception& error)
    {
        Log("{}", error.what());
        return EXIT_FAILURE;
    }
}
