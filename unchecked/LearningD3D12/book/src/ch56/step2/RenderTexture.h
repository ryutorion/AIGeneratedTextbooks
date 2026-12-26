#pragma once

#include "DescriptorHeap.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <string>

// GPUが書き、その後でシェーダーから読むテクスチャ。
class RenderTexture
{
public:
    // 書き方。
    enum class Kind
    {
        Color,   // 描画先として書く
        Depth,   // 深度として書く
        Compute, // コンピュートシェーダーから書く
    };
    struct Desc
    {
        UINT width = 0;
        UINT height = 0;
        Kind kind = Kind::Color;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // Depthでは、常にDepthFormat
        bool shaderWrite = false; // Colorに、シェーダーからも書く
    };

    static constexpr DXGI_FORMAT DepthFormat = DXGI_FORMAT_D32_FLOAT;

    // メモリは、まだ使わない。RenderGraph::Useに渡すと、最初のフレームで置かれる。
    RenderTexture(const Device& device, DescriptorHeap& descriptors, const Desc& desc, const wchar_t* name);

    // 必要なメモリの、大きさと位置の決まり。
    const D3D12_RESOURCE_ALLOCATION_INFO& AllocationInfo() const { return allocation_; }

    // ヒープの中に置き、ビューを作る。置いた直後は、Unusedの使い方。
    void Place(const Device& device, ID3D12Heap* heap, UINT64 offset);
    // 自分だけのメモリに置く。フレームをまたいで中身を使う物に使う。中身は0で、ComputeReadの使い方から始まる。
    void PlaceAlone(const Device& device);
    // 今の場所を手放す。GPUが使い終わってから呼ぶ。
    void Remove() { texture_.Reset(); }

    // まだ置いていなければ、nullptr。
    ID3D12Resource* Get() const { return texture_.Get(); }

    // 全体を消す。色は黒、深度は最も遠い0。ColorかDepthで使える。
    void Clear(ID3D12GraphicsCommandList* list) const;

    // 書くときのビュー。ColorかDepthなら、描画先として設定する。
    D3D12_CPU_DESCRIPTOR_HANDLE Target() const { return targets_->GetCPUDescriptorHandleForHeapStart(); }
    // 書くときのビュー。ComputeかshaderWriteなら、シェーダーに渡す。
    D3D12_GPU_DESCRIPTOR_HANDLE Output() const { return views_.Gpu(1); }
    UINT OutputIndex() const { return views_.Index(1); }
    // 読むときのビュー。
    D3D12_GPU_DESCRIPTOR_HANDLE View() const { return views_.Gpu(0); }
    UINT Index() const { return views_.Index(0); } // 同じビューを、番号で選ぶとき

private:
    // 置いた後で、使い方ごとのビューを作る。
    void CreateViews(const Device& device);

    Desc desc_;
    std::wstring name_;
    D3D12_RESOURCE_ALLOCATION_INFO allocation_{};
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> targets_; // RTVかDSV。Computeでは空
    DescriptorRange views_;                                // 0番がSRV、1番がUAV
};
