#include "SceneRenderer.h"

#include "Barrier.h"
#include "LinearMath.h"

#include <array>
#include <numbers>

SceneRenderer::SceneRenderer(const Device& device, CommandQueue& queue, CommandContext& commands, UINT width,
                             UINT height)
    : device_(device), descriptors_(device), mips_(device),
      cube_(device, queue, commands, SwapChain::ViewFormat, DepthBuffer::Format),
      crate_(device, queue, commands, descriptors_, mips_, LoadImageFile(L"crate.png"), L"Crate Texture"),
      floor_(device, queue, commands, descriptors_, mips_, LoadImageFile(L"floor.png"), L"Floor Texture"),
      frameConstants_(device, L"Frame Constants"), depth_(device, width, height)
{
}

void SceneRenderer::Record(ID3D12GraphicsCommandList10* list, const SwapChain& swapChain, UINT frameIndex,
                           const Camera& camera, float seconds) const
{
    constexpr std::array<float, 4> color{0.01f, 0.05f, 0.17f, 1.0f}; // 赤、緑、青、不透明度。光の量で書く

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
    const D3D12_CPU_DESCRIPTOR_HANDLE depth = depth_.View();
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, DepthBuffer::ClearValue, 0, 0, nullptr);

    // これらの設定は、コマンドリストを始めるたびに消える。毎フレーム指定する。
    list->OMSetRenderTargets(1, &target, FALSE, &depth);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &scissor);

    constexpr float fovY = std::numbers::pi_v<float> / 3.0f; // 縦に60度
    const Float4x4 projection = Perspective(fovY, viewport.Width / viewport.Height, 0.1f);
    // テーブルを使う前に、どのヒープの番地かを教える。
    ID3D12DescriptorHeap* heap = descriptors_.Get();
    list->SetDescriptorHeaps(1, &heap);
    cube_.Begin(list, frameConstants_.Write(frameIndex, {.viewProjection = camera.View() * projection}));

    // 1周しながら、互いの前と後ろを通る3つの立方体。
    const float turn = 2.0f * std::numbers::pi_v<float>;
    for (const float start : {0.0f, turn / 3.0f, turn * 2.0f / 3.0f})
    {
        cube_.Draw(list,
                   {.world = RotationX(seconds * 0.7f) * Translation({0.0f, 0.8f, 1.3f}) *
                             RotationY(start + seconds * 0.5f)},
                   crate_.View());
    }

    // 床。薄く広げた立方体で代用する。
    cube_.Draw(list,
               {.world = Scaling({100.0f, 0.1f, 100.0f}) * Translation({0.0f, -0.05f, 0.0f}), .uvScale = 20.0f},
               floor_.View());

    TextureBarrier(list, swapChain.CurrentBuffer(), RenderTarget, Presentation);
}
