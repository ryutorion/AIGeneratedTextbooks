#include "SwapChain.h"

#include <format>

using Microsoft::WRL::ComPtr;

SwapChain::SwapChain(const Device& device, CommandQueue& queue, const Window& window) : device_(device), queue_(queue)
{
    const DXGI_SWAP_CHAIN_DESC1 desc{
        .Width = static_cast<UINT>(window.ClientWidth()),
        .Height = static_cast<UINT>(window.ClientHeight()),
        .Format = Format,
        .SampleDesc = {.Count = 1},
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, // GPUで描く
        .BufferCount = BufferCount,
        .Scaling = DXGI_SCALING_STRETCH, // ウィンドウと大きさが違えば、引き伸ばす
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
        .AlphaMode = DXGI_ALPHA_MODE_IGNORE, // ウィンドウを透けさせない
    };

    // D3D12では、デバイスではなくキューを渡す。提示も、このキューの順番に並ぶため。
    ComPtr<IDXGISwapChain1> swapChain;
    device_.Check(device_.Factory()->CreateSwapChainForHwnd(queue_.Get(), window.Handle(), &desc, nullptr, nullptr,
                                                            &swapChain),
                  "CreateSwapChainForHwnd");
    device_.Check(swapChain.As(&swapChain_), "QueryInterface(IDXGISwapChain4)");

    // Alt+Enterで、DXGIが勝手に全画面へ切り替えるのを止める。
    device_.Check(device_.Factory()->MakeWindowAssociation(window.Handle(), DXGI_MWA_NO_ALT_ENTER),
                  "MakeWindowAssociation");

    for (UINT i = 0; i < BufferCount; ++i)
    {
        device_.Check(swapChain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])), "IDXGISwapChain::GetBuffer");
        device_.Check(buffers_[i]->SetName(std::format(L"Back Buffer {}", i).c_str()), "ID3D12Resource::SetName");
    }
}

SwapChain::~SwapChain()
{
    queue_.WaitIdle(); // 提示も終わるまで待ってから壊す
}

void SwapChain::Present()
{
    device_.Check(swapChain_->Present(1, 0), "IDXGISwapChain::Present"); // 1 = 画面の更新を1回待って見せる
}
