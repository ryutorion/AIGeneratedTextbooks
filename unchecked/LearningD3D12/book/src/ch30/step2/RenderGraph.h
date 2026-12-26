#pragma once

#include "BarrierPlan.h"
#include "GpuTimer.h"

#include <windows.h>
#include <d3d12.h>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string_view>
#include <vector>

// 1フレームのパスの一覧。各パスが読み書きするテクスチャを宣言すると、間のバリアを自動で置く。
class RenderGraph
{
public:
    struct TextureId
    {
        std::uint32_t index = 0;
    };
    struct Access
    {
        TextureId texture;
        ResourceUse use;
    };
    using RecordFunction = std::function<void(ID3D12GraphicsCommandList10*)>;

    // 前のフレームの内容を消す。
    void Clear();

    // テクスチャを登録する。outsideは、フレームの始まりと終わりでの使い方。
    // keepがtrueなら、フレームの後でも中身を使う。画面のように、最後の行き先に付ける。
    TextureId Import(ID3D12Resource* texture, const ResourceUse& outside, bool keep = false);

    // パスを、実行する順に加える。recordは、Recordの中で呼ばれる。nameは、文字列リテラルを渡す。
    void AddPass(std::string_view name, std::initializer_list<Access> accesses, RecordFunction record);

    // 結果が使われないパスを省き、残りのバリアを決める。すべてのパスを加えた後で呼ぶ。
    void Compile();

    // すべてのパスとバリアを記録する。続いた同じ名前のパスは、1つの区間として時間を測る。
    void Record(ID3D12GraphicsCommandList10* list, GpuTimer& timer) const;

private:
    struct Pass
    {
        std::string_view name;
        RecordFunction record;
    };

    // passのすぐ前に置くバリアを、1回の命令にまとめて記録する。
    void RecordBarriers(ID3D12GraphicsCommandList10* list, std::uint32_t pass) const;

    std::vector<ID3D12Resource*> textures_;
    std::vector<ResourceUse> outside_; // textures_と同じ順
    std::vector<bool> keep_;           // 同じ
    std::vector<Pass> passes_;
    std::vector<TextureAccess> accesses_;
    std::vector<PlannedBarrier> barriers_; // パスの順
};
