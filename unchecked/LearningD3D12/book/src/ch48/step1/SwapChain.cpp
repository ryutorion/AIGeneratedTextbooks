#include "SwapChain.h"

#include "Error.h"

#include <format>
#include <source_location>

using Microsoft::WRL::ComPtr;

SwapChain::SwapChain(const Device& device, CommandQueue& queue, const Window& window)
    : device_(device), queue_(queue), width_(static_cast<UINT>(window.ClientWidth())),
      height_(static_cast<UINT>(window.ClientHeight()))
{
    // 書き込む型はBOOL。C++のboolとは大きさが違う。
    BOOL tearing = FALSE;
    if (SUCCEEDED(device_.Factory()->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing,
                                                         sizeof(tearing))) &&
        tearing)
    {
        flags_ |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }

    const DXGI_SWAP_CHAIN_DESC1 desc{
        .Width = width_,
        .Height = height_,
        .Format = Format,
        .SampleDesc = {.Count = 1},
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT, // GPUで描く
        .BufferCount = BufferCount,
        .Scaling = DXGI_SCALING_STRETCH, // ウィンドウと大きさが違えば、引き伸ばす
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
        .AlphaMode = DXGI_ALPHA_MODE_IGNORE, // ウィンドウを透けさせない
        .Flags = flags_,
    };

    // D3D12では、デバイスではなくキューを渡す。提示も、このキューの順番に並ぶため。
    ComPtr<IDXGISwapChain1> swapChain;
    device_.Check(device_.Factory()->CreateSwapChainForHwnd(queue_.Get(), window.Handle(), &desc, nullptr, nullptr,
                                                            &swapChain),
                  "CreateSwapChainForHwnd");
    device_.Check(swapChain.As(&swapChain_), "QueryInterface(IDXGISwapChain4)");
    device_.Check(swapChain_->SetMaximumFrameLatency(MaxLatency), "IDXGISwapChain2::SetMaximumFrameLatency");

    // Alt+Enterで、DXGIが勝手に全画面へ切り替えるのを止める。
    device_.Check(device_.Factory()->MakeWindowAssociation(window.Handle(), DXGI_MWA_NO_ALT_ENTER),
                  "MakeWindowAssociation");

    const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{
        .Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV,
        .NumDescriptors = BufferCount,
        .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE, // シェーダーからは見えない。RTVでは常にこれ
    };
    device_.Check(device_.Get()->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&renderTargetHeap_)),
                  "CreateDescriptorHeap");
    device_.Check(renderTargetHeap_->SetName(L"Back Buffer RTV Heap"), "ID3D12DescriptorHeap::SetName");
    descriptorSize_ = device_.Get()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    AcquireBuffers();

    // 最後に受け取る。これより後で例外が出ると、閉じる機会がなくなるため。
    presentSlot_ = swapChain_->GetFrameLatencyWaitableObject();
    if (!presentSlot_)
    {
        ThrowError(E_FAIL, "GetFrameLatencyWaitableObject", std::source_location::current());
    }
}

SwapChain::~SwapChain()
{
    queue_.WaitIdle(); // 提示も終わるまで待ってから壊す
    CloseHandle(presentSlot_);
}

void SwapChain::AcquireBuffers()
{
    constexpr D3D12_RENDER_TARGET_VIEW_DESC view{
        .Format = ViewFormat,
        .ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D,
    };
    D3D12_CPU_DESCRIPTOR_HANDLE handle = renderTargetHeap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < BufferCount; ++i)
    {
        device_.Check(swapChain_->GetBuffer(i, IID_PPV_ARGS(&buffers_[i])), "IDXGISwapChain::GetBuffer");
        device_.Check(buffers_[i]->SetName(std::format(L"Back Buffer {}", i).c_str()), "ID3D12Resource::SetName");

        device_.Get()->CreateRenderTargetView(buffers_[i].Get(), &view, handle);
        handle.ptr += descriptorSize_;
    }
}

void SwapChain::Resize(UINT width, UINT height)
{
    queue_.WaitIdle(); // 描画も提示も終わらせる
    for (ComPtr<ID3D12Resource>& buffer : buffers_)
    {
        buffer.Reset(); // 参照が1つでも残っていると、ResizeBuffersは失敗する
    }
    device_.Check(swapChain_->ResizeBuffers(BufferCount, width, height, Format, flags_),
                  "IDXGISwapChain::ResizeBuffers");
    width_ = width;
    height_ = height;
    AcquireBuffers();
}

D3D12_CPU_DESCRIPTOR_HANDLE SwapChain::CurrentRenderTarget() const
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = renderTargetHeap_->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{CurrentIndex()} * descriptorSize_;
    return handle;
}

void SwapChain::WaitForPresentSlot() const
{
    // 画面が消えているときなど、合図が来ないことに備えて、1秒であきらめる。
    if (WaitForSingleObject(presentSlot_, 1000) == WAIT_FAILED)
    {
        ThrowLastError("WaitForSingleObject");
    }
}

void SwapChain::Present()
{
    const UINT interval = verticalSync_ ? 1 : 0;
    const UINT flags = !verticalSync_ && TearingSupported() ? DXGI_PRESENT_ALLOW_TEARING : 0;
    device_.Check(swapChain_->Present(interval, flags), "IDXGISwapChain::Present");
}
