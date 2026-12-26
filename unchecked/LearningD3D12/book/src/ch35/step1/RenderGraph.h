#pragma once

#include "BarrierPlan.h"
#include "Device.h"
#include "GpuTimer.h"
#include "RenderTexture.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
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

    // フレームの中だけで使うテクスチャを登録する。使う時期が重ならなければ、別のテクスチャとメモリを共有する。
    // 最初に使うパスで、全体を消すか、書き切ること。
    TextureId Use(RenderTexture& texture);

    // パスを、実行する順に加える。recordは、Recordの中で呼ばれる。nameは、文字列リテラルを渡す。
    void AddPass(std::string_view name, std::initializer_list<Access> accesses, RecordFunction record);

    // これから加えるパスを、新しいコマンドリストに記録する。
    void StartList() { startList_ = true; }

    // 結果が使われないパスを省き、残りのバリアを決める。すべてのパスを加えた後で呼ぶ。
    // 続いた同じ名前のパスを、1つの区間としてtimerで測る。
    // 新しいRenderTextureがあれば、すべてを置き直す。そのときは、GPUが止まっていること。
    void Compile(const Device& device, GpuTimer& timer);

    // 記録に使うコマンドリストの数。
    std::size_t ListCount() const { return lists_.size(); }

    // index番目のコマンドリストの分を記録する。Compileの後なら、別々のスレッドから同時に呼べる。
    void Record(std::size_t index, ID3D12GraphicsCommandList10* list, const GpuTimer& timer) const;

private:
    struct Pass
    {
        std::string_view name;
        RecordFunction record;
        bool startsList = false;
    };

    // 続いた、同じ名前のパス。firstから、last - 1まで。
    struct Section
    {
        std::uint32_t first = 0;
        std::uint32_t last = 0;
        UINT scope = 0; // GpuTimerの区間の番号
    };

    // 使う時期からメモリの割り当てを決め、Useで登録したテクスチャを置く。
    void PlaceTextures(const Device& device);

    // passのすぐ前に置くバリアを、1回の命令にまとめて記録する。
    void RecordBarriers(ID3D12GraphicsCommandList10* list, std::uint32_t pass) const;

    Microsoft::WRL::ComPtr<ID3D12Heap> heap_; // Useで登録したテクスチャを置く場所
    std::vector<std::uint64_t> offsets_;      // 置いた位置

    std::vector<ID3D12Resource*> textures_;
    std::vector<RenderTexture*> transient_; // textures_と同じ順。Importしたものは、nullptr
    std::vector<ResourceUse> outside_;      // 同じ
    std::vector<bool> keep_;                // 同じ
    std::vector<Pass> passes_;
    std::vector<TextureAccess> accesses_;
    std::vector<PlannedBarrier> barriers_; // パスの順
    std::vector<std::vector<Section>> lists_; // コマンドリストごとの担当
    UINT frameScope_ = 0;
    bool startList_ = false;
};
