#pragma once

#include "DepthPyramid.h"
#include "Device.h"
#include "FrameRing.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "WorkGraph.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <optional>

// 見える物を、コンピュートシェーダーで選び、描く命令をGPUの中で作る。
class Culling
{
public:
    // 命令を分けて作る単位。
    enum Pass : UINT
    {
        Shadow,
        First,  // シーンの1回目。前のフレームで見えていた物
        Second, // シーンの2回目。1回目の物に隠れていない、残りの物
        PassCount,
    };
    static constexpr UINT MaxObjects = 8192;

    Culling(const Device& device, const MeshRenderer& meshes);

    // この枠で前に数えた結果を受け取る。枠が空いてから呼ぶこと。
    void BeginFrame(UINT frameIndex);

    // 選ぶ材料。どれも番地で渡す。
    struct Input
    {
        D3D12_GPU_VIRTUAL_ADDRESS frame = 0;   // FrameConstants
        D3D12_GPU_VIRTUAL_ADDRESS objects = 0; // ObjectConstantsの並び
        D3D12_GPU_VIRTUAL_ADDRESS meshes = 0;  // MeshInfoの並び
        D3D12_GPU_VIRTUAL_ADDRESS meshlets = 0; // Meshletの並び。UsesListが真のときに使う
        UINT objectCount = 0; // 物の順番は、前のフレームと同じにする
        GeometryPath path = GeometryPath::Mesh;
        const DepthPyramid* pyramid = nullptr; // Secondで使う。隠れた物も描くなら、nullptr
    };

    // passの命令を作る。Drawより前に、同じキューで行う。
    void Select(ID3D12GraphicsCommandList10* list, Pass pass, const Input& input);

    // GeometryPath::Graphを使えるか。
    bool HasGraph() const { return graph_.has_value(); }

    // 作った命令で描く。MeshRendererの設定をした後で呼ぶ。pathは、Selectと同じ物。
    void Draw(ID3D12GraphicsCommandList* list, Pass pass, GeometryPath path) const;

    // 数えた結果を、CPUから読めるバッファーへ写す。すべてのDrawの後で呼ぶ。
    void EndFrame(ID3D12GraphicsCommandList7* list) const;

    // FrameRing::Count枚前のフレームで描いた、物の数。Passの順。
    const std::array<UINT, PassCount>& Counts() const { return counts_; }
    // 同じく、一覧に入れたメッシュレットの数。UsesListが真のときだけ、値が入る。
    const std::array<UINT, PassCount>& ListCounts() const { return listCounts_; }

private:
    struct Commands
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> arguments; // DrawCommandの並び
        Microsoft::WRL::ComPtr<ID3D12Resource> count;     // その数。UINTが1つ
        Microsoft::WRL::ComPtr<ID3D12Resource> list;      // 写るメッシュレットの一覧
        Microsoft::WRL::ComPtr<ID3D12Resource> listState; // その数と、DispatchMeshの引数
    };
    // 数を0に戻し、シェーダーから書けるようにする。
    static void Reset(ID3D12GraphicsCommandList7* list, const Commands& commands);

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> meshletPipeline_; // 一覧を作る
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> drawSignature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> meshSignature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> dispatchSignature_;
    Microsoft::WRL::ComPtr<ID3D12CommandSignature> listSignature_;
    std::optional<WorkGraph> graph_;
    std::array<Commands, PassCount> commands_;
    Microsoft::WRL::ComPtr<ID3D12Resource> seen_; // 物ごとに、前のフレームで見えたら1
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    const UINT* results_ = nullptr;
    std::array<UINT, PassCount> counts_{};
    std::array<UINT, PassCount> listCounts_{};
    UINT frame_ = 0;
};
