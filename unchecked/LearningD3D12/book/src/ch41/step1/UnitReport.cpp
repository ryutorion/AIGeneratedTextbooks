#include "UnitReport.h"

#include "CommandContext.h"
#include "CommandQueue.h"
#include "GpuTimer.h"
#include "Log.h"
#include "Statistics.h"
#include "UnitLoad.h"

#include <d3d12.h>

#include <algorithm>
#include <array>
#include <vector>

namespace
{
struct Row
{
    const char* title;
    UnitLoad::Kind kind;
    UINT amount;
    bool halfFloat = true;
    const char* unit = "";
};

constexpr std::array Rows{
    Row{"計算", UnitLoad::Kind::Math, 1, true, "回の計算"},
    Row{"計算、量を2倍", UnitLoad::Kind::Math, 2, true, "回の計算"},
    Row{"16KBの範囲を読む", UnitLoad::Kind::Cache, 1, true, "回の読み取り"},
    Row{"256MBの範囲を読む", UnitLoad::Kind::Memory, 1, true, "回の読み取り"},
    Row{"塗り重ね、RGBA16F", UnitLoad::Kind::Fill, 1, true, "画素"},
    Row{"塗り重ね、RGBA8", UnitLoad::Kind::Fill, 1, false, "画素"},
    Row{"捨てられる三角形", UnitLoad::Kind::Triangles, 1, true, "個"},
};
} // namespace

void ReportUnits(const Device& device, UINT rounds)
{
    CommandQueue queue(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Unit Queue");
    CommandContext commands(device, D3D12_COMMAND_LIST_TYPE_DIRECT, L"Unit List");
    GpuTimer timer(device, queue);
    UnitLoad load(device);

    std::array<std::vector<double>, Rows.size()> times;
    for (UINT round = 0; round <= rounds; ++round)
    {
        for (std::size_t i = 0; i < Rows.size(); ++i)
        {
            timer.BeginFrame(0);
            const UINT scope = timer.Reserve(Rows[i].title);
            load.halfFloat = Rows[i].halfFloat;
            ID3D12GraphicsCommandList10* list = commands.Begin();
            timer.Begin(list, scope);
            load.Record(list, Rows[i].kind, Rows[i].amount);
            timer.End(list, scope);
            timer.EndFrame(list);
            queue.Wait(queue.Execute(commands.End()));

            timer.BeginFrame(0); // 今の結果を受け取る
            if (round > 0) // 1周目は、準備の仕事が混ざるので捨てる
            {
                times[i].push_back(std::ranges::find(timer.Results(), Rows[i].title, &GpuTimer::Result::name)->latest);
            }
        }
    }

    for (std::size_t i = 0; i < Rows.size(); ++i)
    {
        const Summary summary = Summarize(times[i]);
        const double work = static_cast<double>(UnitLoad::WorkCount(Rows[i].kind)) * Rows[i].amount;
        Log("  {:<24} {:6.3f} ({:.3f}〜{:.3f}) ミリ秒  毎秒 {:7.1f}億{}", Rows[i].title, summary.median, summary.smallest,
            summary.largest, work / summary.median / 1.0e5, Rows[i].unit);
    }
}
