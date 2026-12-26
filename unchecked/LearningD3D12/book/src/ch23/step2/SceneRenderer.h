#pragma once

#include "Camera.h"
#include "CommandContext.h"
#include "CommandQueue.h"
#include "DepthBuffer.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "FrameConstantBuffer.h"
#include "GpuModel.h"
#include "Mesh.h"
#include "MeshRenderer.h"
#include "MipGenerator.h"
#include "RenderQueue.h"
#include "SwapChain.h"
#include "Texture.h"

#include <windows.h>
#include <d3d12.h>

#include <vector>

// 1フレーム分の描画を組み立てる。何をどの順に描くかは、ここに集める。
class SceneRenderer
{
public:
    SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands, UINT width, UINT height);

    // 描画先の大きさが変わったら呼ぶ。GPUが何も使っていないときに限る。
    void Resize(UINT width, UINT height) { depth_ = DepthBuffer(device_, width, height); }

    // バックバッファーへの描画を記録する。frameIndexはフレームの枠の番号、secondsは始めてからの秒数。
    void Record(ID3D12GraphicsCommandList10* list, const SwapChain& swapChain, UINT frameIndex, const Camera& camera,
                float seconds);

private:
    // 描く物を、すべて一覧に加える。
    void AddObjects(float seconds);

    const Device& device_;
    DescriptorHeap descriptors_;
    MipGenerator mips_;
    MeshRenderer meshes_;
    Mesh cube_;
    Mesh sphere_;
    GpuModel vase_;
    Texture crate_;
    Texture floor_;
    FrameConstantBuffer<FrameConstants> frameConstants_;
    DepthBuffer depth_;
    RenderQueue queue_;
    std::vector<Float4x4> scattered_;
};
