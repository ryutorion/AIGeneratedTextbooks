#pragma once

#include "DescriptorHeap.h"
#include "Device.h"
#include "RenderGraph.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <vector>

// 強い光が、周りへにじむ様子を作る。
class Bloom
{
public:
    // widthとheightは、シーンの大きさ。中では、縦も横も半分から始めて、さらに縮めていく。
    Bloom(const Device& device, DescriptorHeap& descriptors, UINT width, UINT height);

    // sceneをぼかすパスを、graphに加える。sceneViewは、sceneのSRVの番地。戻り値は、ぼかした結果。
    RenderGraph::TextureId AddPasses(RenderGraph& graph, RenderGraph::TextureId scene,
                                     D3D12_GPU_DESCRIPTOR_HANDLE sceneView) const;

    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return levels_[0].images[0].views.Gpu(0); }

private:
    // 横のぼかしと縦のぼかしで、交互に読み書きする2枚。
    struct Image
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        DescriptorRange views; // 0番がSRV、1番がUAV
    };

    // 1段進むごとに、縦も横も半分になる。
    struct Level
    {
        UINT width = 0;
        UINT height = 0;
        std::array<Image, 2> images;
    };

    // graphに登録した画像と、そのビュー。
    struct Input
    {
        RenderGraph::TextureId texture;
        D3D12_GPU_DESCRIPTOR_HANDLE view;
    };
    struct Output
    {
        RenderGraph::TextureId texture;
        const Image* image;
    };

    // levelの大きさでoutputへ書くパスを加える。coarseは、混ぜる粗い段。混ぜないならnullptr。
    void AddPass(RenderGraph& graph, ID3D12PipelineState* pipeline, const Level& level, const Input& source,
                 const Input* coarse, const Output& output, bool vertical) const;

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> downPipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> blurPipeline_;
    std::vector<Level> levels_;
};
