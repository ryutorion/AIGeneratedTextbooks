#include "BudgetRun.h"
#include "Camera.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "DebugLayer.h"
#include "CrashContext.h"
#include "CrashDrill.h"
#include "CrashOutbox.h"
#include "Device.h"
#include "Error.h"
#include "Files.h"
#include "FrameReport.h"
#include "FrameRing.h"
#include "Image.h"
#include "LinearMath.h"
#include "LoadComparison.h"
#include "Log.h"
#include "Markers.h"
#include "OverlapReport.h"
#include "PipelineReport.h"
#include "SceneRenderer.h"
#include "TimeoutReport.h"
#include "SwapChain.h"
#include "Text.h"
#include "UnitReport.h"
#include "Window.h"

#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

static_assert(D3D12_SDK_VERSION == 621, "Agility SDK 1.621のヘッダーが使われていません");

// d3d12.dllは、EXEが公開するこの2つの値を見て、読み込むD3D12Core.dllを決める。
extern "C" __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
extern "C" __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";

namespace
{
constexpr std::size_t RecordedFrames = 600; // Pキーで記録する枚数。毎秒60枚なら10秒
constexpr std::size_t MaterialFrames = 400; // 32種類がすべて現れるまでの枚数より、少し長く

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

// 毎秒の枚数、VRAMの使用量、GPUの時間を、タイトルに出す。
void ShowTimes(const Window& window, const Device& device, const SceneRenderer& renderer, double framesPerSecond)
{
    constexpr double gigabyte = 1024.0 * 1024.0 * 1024.0;
    const Device::VideoMemory memory = device.QueryVideoMemory();
    std::wstring title = std::format(L"Renderer  {:.0f} fps  VRAM {:.2f} / {:.2f} GB  絵 {:.0f}MB（読み込み中 {}）  露出 {:+.1f}", framesPerSecond,
                                     static_cast<double>(memory.usage) / gigabyte,
                                     static_cast<double>(memory.budget) / gigabyte, static_cast<double>(renderer.PictureUsage().tiles) / 16.0,
                                     renderer.PictureUsage().loading, renderer.ExposureStops());
    for (const GpuTimer::Result& time : renderer.GpuTimes())
    {
        title += std::format(L"  {} {:.2f} ms", ToUtf16(time.name), time.milliseconds);
    }
    window.SetTitle(title);
}

// 直前に届いた1フレームの、区間の並び。フレームの始まりを0とする。
void LogTimeline(const std::vector<GpuTimer::Result>& times)
{
    const auto frame = std::ranges::find(times, "フレーム", &GpuTimer::Result::name);
    if (frame == times.end())
    {
        return;
    }
    for (const GpuTimer::Result& time : times)
    {
        const double start = time.start - frame->start;
        Log("  {:<10} {:6.3f} 〜 {:6.3f} ミリ秒", time.name, start, start + time.latest);
    }
}

// 入力に応じて、カメラを回して動かす。elapsedは、前のフレームからの秒数。
void MoveCamera(Camera& camera, Window& window, float elapsed)
{
    // マウスの量は、動かした分そのもの。経過時間を掛けると、かえって不均一になる。
    constexpr float sensitivity = 0.0025f; // 1目盛りあたりのラジアン
    const POINT mouse = window.TakeMouseMovement();
    camera.Turn(static_cast<float>(mouse.x) * sensitivity, static_cast<float>(mouse.y) * sensitivity);

    const auto axis = [&window](unsigned char positive, unsigned char negative)
    { return static_cast<float>(window.IsKeyDown(positive)) - static_cast<float>(window.IsKeyDown(negative)); };

    const Float3 direction{axis('D', 'A'), axis('E', 'Q'), axis('W', 'S')};
    if (direction != Float3{})
    {
        const float speed = window.IsKeyDown(VK_SHIFT) ? 12.0f : 3.0f; // 1秒に進む距離
        camera.Move(Normalize(direction) * (speed * elapsed)); // 斜めでも同じ速さにする
    }
}

// budgetRunがあれば、操作を受け付けず、決まった場所を回って終わる。
int RunFrames(const Device& device, FrameRing& ring, Window& window, SwapChain& swapChain, SceneRenderer& renderer,
              CommandQueue& queue, CommandContext& commands, BudgetRun* budgetRun)
{
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const auto inMilliseconds = [](Clock::duration duration)
    { return std::chrono::duration<double, std::milli>(duration).count(); };

    const Clock::time_point start = Clock::now();
    Clock::time_point previous = start;
    Clock::time_point titleTime = start; // タイトルを書き換えた時刻
    std::uint64_t titleFrames = 0;
    Clock::duration longest{};
    Clock::duration endTotal{};
    Clock::duration waitTotal{};
    Clock::duration recordTotal{};
    std::uint64_t frames = 0;
    FrameRecorder recorder;
    int cpuLoad = 0;  // 1フレームに、わざと使うCPU時間。ミリ秒
    UINT gpuLoad = 0; // わざと足すGPUの仕事。0から3段
    std::size_t materialTiming = 0; // MaterialShow::Timingの順
    std::size_t gpuLoadKind = 0; // その種類。UnitLoad::Kindの順

    Camera camera({0.0f, 2.0f, -4.0f}, 0.0f, 0.4f); // 少し下を向く

    swapChain.WaitForPresentSlot(); // 最初のフレームの分
    Clock::time_point frameStart = Clock::now();
    while (window.PumpMessages())
    {
        if (window.IsMinimized())
        {
            window.WaitForMessages(INFINITE);
            previous = Clock::now();
            frameStart = previous;
            continue;
        }

        if (window.TakeKeyPress('V'))
        {
            swapChain.SetVerticalSync(!swapChain.VerticalSync());
            Log("垂直同期      : {} (フレーム {})", swapChain.VerticalSync() ? "有効" : "無効", frames);
        }

        if (window.TakeKeyPress('P'))
        {
            recorder.Start(RecordedFrames);
            Log("記録          : {}枚の時間を記録します", RecordedFrames);
        }

        if (window.TakeKeyPress('1'))
        {
            cpuLoad = cpuLoad < 12 ? cpuLoad + 4 : 0;
            Log("CPUの負荷     : 1フレームに{}ミリ秒", cpuLoad);
        }

        if (window.TakeKeyPress('2'))
        {
            gpuLoad = gpuLoad < 3 ? gpuLoad + 1 : 0;
            renderer.SetLoad(static_cast<UnitLoad::Kind>(gpuLoadKind), gpuLoad);
            Log("GPUの負荷     : {} {}段目", UnitLoad::Names[gpuLoadKind], gpuLoad);
        }

        if (window.TakeKeyPress('3'))
        {
            gpuLoadKind = (gpuLoadKind + 1) % UnitLoad::Names.size();
            renderer.SetLoad(static_cast<UnitLoad::Kind>(gpuLoadKind), gpuLoad);
            Log("GPUの負荷     : {} {}段目", UnitLoad::Names[gpuLoadKind], gpuLoad);
        }

        if (window.TakeKeyPress('B'))
        {
            renderer.ToggleBloom();
        }

        if (window.TakeKeyPress('J'))
        {
            renderer.NextGeometryPath();
            Log("三角形の作り方: {}", ToText(renderer.Path()));
        }
        if (window.TakeKeyPress('T'))
        {
            renderer.ToggleRayShadows();
            Log("影            : {}", renderer.RayShadowsEnabled() ? "レイ" : "シャドウマップ");
        }
        if (window.TakeKeyPress('K'))
        {
            renderer.ToggleReflections();
            Log("映り込み      : {}", renderer.ReflectionsEnabled() ? "レイ" : "景色だけ");
        }
        if (window.TakeKeyPress('O'))
        {
            renderer.NextTraceOrder();
            Log("レイの進め方  : {}", ToText(renderer.CurrentTraceOrder()));
        }
        if (window.TakeKeyPress('U'))
        {
            renderer.NextBushDetail();
            const UINT detail = renderer.BushDetail();
            Log("葉の地図      : 細かさ{}", detail == BushShape::NoMap ? 0 : BushShape::Levels[detail - 1]);
        }
        if (window.TakeKeyPress('G'))
        {
            renderer.ToggleOcclusion();
            Log("隠れた物      : {}", renderer.OcclusionEnabled() ? "省く" : "省かない");
        }

        if (window.TakeKeyPress('X'))
        {
            renderer.ToggleAsync();
            Log("ブルーム      : {}のキュー", renderer.AsyncEnabled() ? "計算" : "描画");
        }

        if (window.TakeKeyPress('N'))
        {
            recorder.Start(MaterialFrames);
            renderer.ShowMaterials(static_cast<MaterialShow::Timing>(materialTiming), ring.Releases());
            Log("材質の見本    : {}", MaterialShow::Names[materialTiming]);
        }

        if (window.TakeKeyPress('4'))
        {
            materialTiming = (materialTiming + 1) % MaterialShow::Names.size();
            Log("PSOの作り方   : {}", MaterialShow::Names[materialTiming]);
        }

        if (window.TakeKeyPress('0'))
        {
            Log("デバイスを、わざと失わせます");
            device.Remove();
        }

        if (window.TakeKeyPress('L'))
        {
            renderer.ReloadPictures();
        }

        if (window.TakeKeyPress('F'))
        {
            renderer.NextPictureLoader();
        }

        if (window.TakeKeyPress('C'))
        {
            renderer.ToggleMipColors();
        }

        if (window.TakeKeyPress('M'))
        {
            renderer.TogglePictureLimit();
        }

        if (window.TakeKeyPress('R'))
        {
            try
            {
                renderer.ReloadTextures(queue, commands, ring.Releases());
            }
            catch (const std::exception& error) // 画像を保存している途中かもしれない。古い画像で描き続ける
            {
                device.CheckRemoved();
                Log("画像を読めません: {}", error.what());
            }
        }

        // ウィンドウを極端に縮めると、高さが0になることがある。バックバッファーは1以上にする。
        const UINT width = static_cast<UINT>(std::max(window.ClientWidth(), 1));
        const UINT height = static_cast<UINT>(std::max(window.ClientHeight(), 1));
        if (width != swapChain.Width() || height != swapChain.Height())
        {
            swapChain.Resize(width, height); // GPUの完了も待つ
            renderer.Resize(width, height);
            Log("描画領域      : {} x {} (フレーム {})", width, height, frames);
        }

        const Clock::time_point now = Clock::now();
        const float elapsed = std::chrono::duration<float>(now - previous).count();
        const float exposure = static_cast<float>(window.IsKeyDown(VK_UP)) - static_cast<float>(window.IsKeyDown(VK_DOWN));
        renderer.AdjustExposure(exposure * elapsed * 2.0f); // 1秒で2段
        longest = std::max(longest, now - previous);
        previous = now;
        ++frames;

        if (now - titleTime >= std::chrono::milliseconds(500)) // 毎フレームでは、読めないうえに遅い
        {
            ShowTimes(window, device, renderer,
                      static_cast<double>(frames - titleFrames) / Seconds(now - titleTime).count());
            titleTime = now;
            titleFrames = frames;
        }

        // 止まっていた後に、大きく飛ばないようにする。
        MoveCamera(camera, window, std::min(elapsed, 0.1f));
        if (budgetRun)
        {
            camera = budgetRun->View();
        }

        if (frames <= 5)
        {
            Log("フレーム{}     : 枠{}番、バックバッファー{}番", frames, ring.CurrentIndex(), swapChain.CurrentIndex());
        }

        if (cpuLoad > 0)
        {
            PIXScopedEvent(PIX_COLOR(255, 80, 80), L"負荷 %d ms", cpuLoad);
            const Clock::time_point end = Clock::now() + std::chrono::milliseconds(cpuLoad);
            while (Clock::now() < end)
            {
                YieldProcessor();
            }
        }

        UpdateCrashContext({
            .frame = frames,
            .seconds = Seconds(now - start).count(),
            .width = swapChain.Width(),
            .height = swapChain.Height(),
            .camera = {camera.Position().x, camera.Position().y, camera.Position().z},
            .asyncCompute = renderer.AsyncEnabled(),
            .gpuLoad = gpuLoad,
            .vramUsage = device.QueryVideoMemory().usage,
        });

        const Clock::time_point recording = Clock::now();
        {
            PIXScopedEvent(PIX_COLOR(80, 160, 255), L"記録 %llu", frames);
            renderer.Render(ring, swapChain, camera, std::chrono::duration<float>(now - start).count());
        }
        const Clock::time_point ending = Clock::now();
        recordTotal += ending - recording;
        {
            PIXScopedEvent(PIX_COLOR(80, 220, 120), L"送信と提示");
            ring.EndFrame(swapChain);
        }

        // 提示の列と枠の両方が空くのを待ってから、ループの先頭に戻って入力を読む。
        const Clock::time_point waiting = Clock::now();
        {
            PIXScopedEvent(PIX_COLOR(160, 160, 160), L"空きを待つ");
            swapChain.WaitForPresentSlot();
            ring.WaitForFreeSlot();
        }
        endTotal += waiting - ending;
        const Clock::time_point finished = Clock::now();
        waitTotal += finished - waiting;

        if (budgetRun && budgetRun->Add(renderer.GpuTimes(), inMilliseconds(waiting - frameStart),
                                        static_cast<double>(device.QueryVideoMemory().usage >> 20)))
        {
            return budgetRun->Report() ? EXIT_SUCCESS : EXIT_FAILURE;
        }

        if (recorder.Add(inMilliseconds(finished - frameStart), inMilliseconds(waiting - frameStart),
                         renderer.LatestGpuFrameTime(), FrameRing::Count))
        {
            for (const std::string& line : DescribeFrames(recorder.Samples()))
            {
                Log("  {}", line);
            }
            LogTimeline(renderer.GpuTimes());
            SaveFrames(ExecutableFolder() / L"frames.csv", recorder.Samples());
            Log("保存          : frames.csv");
        }
        frameStart = Clock::now(); // 保存に使った時間は、次のフレームに含めない
    }

    Log("フレーム数    : {} ({:.1f}秒)", frames, Seconds(Clock::now() - start).count());
    const Device::VideoMemory memory = device.QueryVideoMemory();
    Log("VRAM          : 使用 {}MB、予算 {}MB", memory.usage >> 20, memory.budget >> 20);
    Log("最長の間隔    : {:.1f}ミリ秒", Seconds(longest).count() * 1000.0);
    if (frames > 0)
    {
        const auto average = [frames](Clock::duration total)
        { return Seconds(total).count() * 1000.0 / static_cast<double>(frames); };
        Log("平均の間隔    : {:.2f}ミリ秒 (EndFrameの中 {:.2f}、空きを待つ {:.2f})", average(Clock::now() - start),
            average(endTotal), average(waitTotal));
        Log("記録の時間    : 平均{:.3f}ミリ秒", average(recordTotal));
        const auto& drawn = renderer.DrawnObjects().Counts();
        Log("描いた物      : 影 {}、シーン {} + {}（全部で{}）", renderer.RayShadowsEnabled() ? 0 : drawn[Culling::Shadow], drawn[Culling::First],
            renderer.OcclusionEnabled() ? drawn[Culling::Second] : 0, renderer.ObjectCount());
        const GeometryCounter::Counts& counts = renderer.GeometryCounts();
        Log("シーンの三角形: {}個を送り、{}個が残った（{}を{}回）", counts.triangles, counts.drawnTriangles,
            ToText(renderer.Path()), counts.shaderRuns);
        const auto& listed = renderer.DrawnObjects().ListCounts();
        Log("一覧の数      : {} + {}", listed[Culling::First], renderer.OcclusionEnabled() ? listed[Culling::Second] : 0);
        const Reflections::WaveCounts& waves = renderer.ReflectionWaves();
        if (waves.waves > 0)
        {
            Log("レイのまとまり: {}個、平均{:.1f}本、同じシェーダーへ進んだ物 {:.1f}%", waves.waves,
                static_cast<double>(waves.rays) / waves.waves, 100.0 * waves.sameShader / waves.waves);
        }
        Log("葉を調べた回数: {}", waves.leafTests);
        for (const GpuTimer::Result& time : renderer.GpuTimes())
        {
            Log("GPUの時間     : {} {:.3f}ミリ秒", time.name, time.milliseconds);
        }
    }
    return window.ExitCode();
}
} // namespace

int main(int argc, char* argv[])
{
    const std::vector<std::string_view> arguments(argv + 1, argv + argc);
    try
    {
        // 宣言と逆の順に壊れる。GPUを使うオブジェクトは、Deviceより後に宣言する。
        DeviceOptions options;
        SessionMark session(UserDataFolder() / L"session.running");
        options.dred |= std::ranges::contains(arguments, "dred");
        options.dump = ParseDumpOptions(arguments);
        if (session.PreviousFailed())
        {
            // 同じ問題がもう一度起きるかもしれない。この回だけ、詳しく記録する。
            Log("前回の終了    : 正しく終わっていません。今回は、詳しく記録します");
            options.dred = true;
            options.dump.driver |= D3D12_DUMP_FILE_DRIVER_OPTION_EVENT_MARKERS;
            options.dump.markers = true;
        }
        options.aftermath = std::ranges::contains(arguments, "aftermath");
        const Device device(options);
        PrintRuntime();
        Log("EXEの番号     : {}", ExecutableId());
        Log("DRED          : {}", options.dred ? "有効" : "無効");
        ReportTimeout(device);
        if (std::ranges::contains(arguments, "stable")) // GPUの周波数を固定する
        {
            Log("周波数の固定  : {}", device.HoldClocks() ? "有効" : "開発者モードではないので、できません");
        }
        if (std::ranges::contains(arguments, "nocache")) // 初めて起動したパソコンの条件に近づける
        {
            Log("PSOのキャッシュ: {}", device.DisableShaderCaches() ? "使わない" : "開発者モードではないので、止められません");
        }
        if (!arguments.empty() && arguments[0] == "compare") // Renderer.exe compare 回数 stable
        {
            CompareLoadMethods(device, arguments.size() >= 2 ? std::stoul(argv[2]) : 5);
            session.Finish();
            return EXIT_SUCCESS;
        }

        if (!arguments.empty() && arguments[0] == "pipelines") // Renderer.exe pipelines nocache
        {
            ReportPipelines(device);
            session.Finish();
            return EXIT_SUCCESS;
        }
        if (!arguments.empty() && arguments[0] == "overlap") // Renderer.exe overlap stable
        {
            ReportOverlap(device, 20);
            session.Finish();
            return EXIT_SUCCESS;
        }
        if (!arguments.empty() && arguments[0] == "drill") // Renderer.exe drill loop
        {
            RunCrashDrill(device, arguments);
            session.Finish();
            return EXIT_SUCCESS;
        }
        if (!arguments.empty() && arguments[0] == "units") // Renderer.exe units stable
        {
            ReportUnits(device, 50);
            session.Finish();
            return EXIT_SUCCESS;
        }

        CommandQueue queue(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Main Queue");
        CommandContext commands(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Main List");
        commands.Begin(); // まだ何も記録しない
        const UINT64 first = queue.Execute(commands.End());
        queue.Wait(first);
        Log("最初の仕事    : GPUが{}番まで完了", first);

        const ComLibrary com; // 画像を読むため

        Window window(L"Renderer", 1280, 720);
        Log("DPI認識       : {}", window.IsPerMonitorV2() ? "PerMonitorV2" : "PerMonitorV2ではない");
        Log("DPI           : {} ({}%)", window.Dpi(), window.Dpi() * 100 / USER_DEFAULT_SCREEN_DPI);
        Log("描画領域      : {} x {}", window.ClientWidth(), window.ClientHeight());
        Log("画面の更新    : 毎秒{}回", window.RefreshRate());

        SwapChain swapChain(device, queue, window);
        Log("スワップチェーン: バックバッファー{}枚、最初は{}番", SwapChain::BufferCount, swapChain.CurrentIndex());
        Log("ティアリング  : {}", swapChain.TearingSupported() ? "対応 (Vキーで垂直同期を切り替え)" : "非対応");
        SceneRenderer renderer(device, queue, commands, swapChain.Width(), swapChain.Height());
        Log("スレッドの並べ替え: {}", device.Features().actuallyReorders ? "このGPUは、頼まれると並べ替える" : "このGPUは、頼まれても並べ替えない");

        FrameRing ring(device, queue);
        Log("フレームの枠  : {}個", FrameRing::Count);
        std::optional<BudgetRun> budgetRun;
        if (!arguments.empty() && arguments[0] == "budget") // Renderer.exe budget stable
        {
            const std::vector<std::byte> text = ReadFileBytes(ExecutableFolder() / L"Assets" / L"budget.json");
            budgetRun.emplace(Budget::Parse({reinterpret_cast<const char*>(text.data()), text.size()}));
            swapChain.SetVerticalSync(false); // 画面の更新を待たずに、早く終わらせる
        }
        const int exitCode = RunFrames(device, ring, window, swapChain, renderer, queue, commands,
                                       budgetRun ? &*budgetRun : nullptr);
        session.Finish();
        return exitCode;
    }
    catch (const std::exception& error)
    {
        Log("{}", error.what());
        return EXIT_FAILURE;
    }
}
