#include "OverlapReport.h"

#include "CommandContext.h"
#include "CommandQueue.h"
#include "GpuTimer.h"
#include "Log.h"
#include "Statistics.h"
#include "UnitLoad.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
struct Work
{
    const char* name;
    UnitLoad::Kind kind;
    UINT amount; // どれも、2ミリ秒から4ミリ秒になる量
};

constexpr std::array DirectWorks{
    Work{"三角形", UnitLoad::Kind::Triangles, 4},
    Work{"塗り重ね", UnitLoad::Kind::Fill, 1},
    Work{"計算", UnitLoad::Kind::Math, 1},
    Work{"VRAM", UnitLoad::Kind::Memory, 1},
};
constexpr std::array ComputeWorks{
    Work{"計算", UnitLoad::Kind::Math, 1},
    Work{"キャッシュ", UnitLoad::Kind::Cache, 14},
    Work{"VRAM", UnitLoad::Kind::Memory, 1},
};

// 1つのキューと、そこで動かす負荷。
class Lane
{
public:
    Lane(const Device& device, D3D12_COMMAND_LIST_TYPE type, const wchar_t* name)
        : device_(device), queue_(device, type, name), commands_(device, type, name), timer_(device, queue_), load_(device)
    {
    }

    // gateがvalueになったら始まる仕事を送る。
    void Submit(std::initializer_list<Work> works, ID3D12Fence* gate, UINT64 value)
    {
        timer_.BeginFrame(0);
        const UINT scope = timer_.Reserve("仕事");
        ID3D12GraphicsCommandList10* list = commands_.Begin();
        timer_.Begin(list, scope);
        for (const Work& work : works)
        {
            load_.Record(list, work.kind, work.amount);
        }
        timer_.End(list, scope);
        timer_.EndFrame(list);
        device_.Check(queue_.Get()->Wait(gate, value), "ID3D12CommandQueue::Wait");
        finished_ = queue_.Execute(commands_.End());
    }

    // 終わるのを待ち、始まりと長さを返す。
    GpuTimer::Result Finish()
    {
        queue_.Wait(finished_);
        timer_.BeginFrame(0);
        return timer_.Results().front();
    }

private:
    const Device& device_;
    CommandQueue queue_;
    CommandContext commands_;
    GpuTimer timer_;
    UnitLoad load_;
    UINT64 finished_ = 0;
};
} // namespace

void ReportOverlap(const Device& device, UINT rounds)
{
    Lane direct(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Direct Lane");
    Lane compute(device, D3D12_COMMAND_LIST_TYPE_COMPUTE, L"Compute Lane");
    ComPtr<ID3D12Fence> gate; // 両方を送り終えてから開く、スタートの合図
    device.Check(device.Get()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)), "CreateFence");
    device.Check(gate->SetName(L"Start Gate"), "ID3D12Fence::SetName");
    UINT64 start = 0;

    Log("  描画のキュー＋計算のキュー: 続けて → 重ねて");
    for (const Work& first : DirectWorks)
    {
        for (const Work& second : ComputeWorks)
        {
            std::vector<double> sequential;
            std::vector<double> overlapped;
            for (UINT round = 0; round < rounds; ++round)
            {
                direct.Submit({first, second}, gate.Get(), ++start);
                device.Check(gate->Signal(start), "ID3D12Fence::Signal");
                sequential.push_back(direct.Finish().latest);

                ++start;
                direct.Submit({first}, gate.Get(), start);
                compute.Submit({second}, gate.Get(), start);
                device.Check(gate->Signal(start), "ID3D12Fence::Signal");
                const GpuTimer::Result a = direct.Finish();
                const GpuTimer::Result b = compute.Finish();
                overlapped.push_back(std::max(a.start + a.latest, b.start + b.latest) - std::min(a.start, b.start));
            }
            const double before = Summarize(sequential).median;
            const double after = Summarize(overlapped).median;
            Log("  {:<12} ＋ {:<14} {:6.3f} → {:6.3f} ミリ秒  {:+.0f}%", first.name, second.name, before, after,
                (after / before - 1.0) * 100.0);
        }
    }
}
