#include "SceneRenderer.h"

#include "Barrier.h"
#include "LinearMath.h"

#include <array>
#include <numbers>

SceneRenderer::SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands)
    : cube_(device, queue, commands, SwapChain::Format)
{
}

void SceneRenderer::Record(ID3D12GraphicsCommandList10* list, const SwapChain& swapChain, float seconds) const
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

    constexpr float fovY = std::numbers::pi_v<float> / 3.0f; // 縦に60度
    const Float4x4 world = RotationX(seconds * 0.7f) * RotationY(seconds);
    const Float4x4 view = Translation({0.0f, 0.0f, 3.0f}); // カメラを3だけ下げる代わりに、世界を3だけ奥へ
    const Float4x4 projection = Perspective(fovY, viewport.Width / viewport.Height, 0.1f, 100.0f);
    cube_.Draw(list, {.transform = world * view * projection});

    TextureBarrier(list, swapChain.CurrentBuffer(), RenderTarget, Presentation);
}
