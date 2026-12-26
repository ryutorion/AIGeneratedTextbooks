#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "Cube.h"
#include "Device.h"
#include "FrameConstantBuffer.h"
#include "SwapChain.h"

#include <windows.h>
#include <d3d12.h>

// 1フレーム分の描画を組み立てる。何をどの順に描くかは、ここに集める。
class SceneRenderer
{
public:
    SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands);

    // バックバッファーへの描画を記録する。frameIndexはフレームの枠の番号、secondsは始めてからの秒数。
    void Record(ID3D12GraphicsCommandList10* list, const SwapChain& swapChain, UINT frameIndex, float seconds) const;

private:
    Cube cube_;
    FrameConstantBuffer<FrameConstants> frameConstants_;
};
