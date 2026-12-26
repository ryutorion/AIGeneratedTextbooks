#pragma once

#include "CommandQueue.h"
#include "Device.h"
#include "Window.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>

// ウィンドウに見せる絵の置き場所。数枚のバックバッファーを順番に使う。
// queueとwindowより後に作り、先に壊す。
class SwapChain
{
public:
    static constexpr UINT BufferCount = 3;
    static constexpr DXGI_FORMAT Format = DXGI_FORMAT_R8G8B8A8_UNORM; // 作るとき。フリップモデルでは、SRGBを選べない
    static constexpr DXGI_FORMAT ViewFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; // 描くとき。GPUが変換して書く
    static constexpr UINT MaxLatency = 2; // 画面に出るのを待つフレームの上限。FrameRing::Countにそろえる

    SwapChain(const Device& device, CommandQueue& queue, const Window& window);
    ~SwapChain();

    SwapChain(const SwapChain&) = delete;
    SwapChain& operator=(const SwapChain&) = delete;

    // 次に描くバックバッファーの番号。Presentを呼ぶたびに変わる。
    UINT CurrentIndex() const { return swapChain_->GetCurrentBackBufferIndex(); }
    ID3D12Resource* CurrentBuffer() const { return buffers_[CurrentIndex()].Get(); }

    // バックバッファーの大きさ。ウィンドウの大きさとは違うことがある。
    UINT Width() const { return width_; }
    UINT Height() const { return height_; }

    // 次に描くバックバッファーを、描画先として指すためのハンドル。
    D3D12_CPU_DESCRIPTOR_HANDLE CurrentRenderTarget() const;

    // バックバッファーを作り直す。GPUが使い終わるまで待つので、毎フレーム呼ばないこと。
    void Resize(UINT width, UINT height);

    // 提示の列に空きができるまで待つ。Present 1回につき、1回だけ呼ぶ。
    void WaitForPresentSlot() const;

    // 描いた絵を見せる。
    void Present();

    // trueなら画面の更新に合わせて見せる。falseなら待たずに見せる。
    void SetVerticalSync(bool enabled) { verticalSync_ = enabled; }
    bool VerticalSync() const { return verticalSync_; }
    bool TearingSupported() const { return (flags_ & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0; }

private:
    void AcquireBuffers();

    const Device& device_;
    CommandQueue& queue_;
    Microsoft::WRL::ComPtr<IDXGISwapChain4> swapChain_;
    UINT flags_ = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    HANDLE presentSlot_ = nullptr;
    bool verticalSync_ = true;
    std::array<Microsoft::WRL::ComPtr<ID3D12Resource>, BufferCount> buffers_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> renderTargetHeap_;
    UINT descriptorSize_ = 0;
    UINT width_ = 0;
    UINT height_ = 0;
};
