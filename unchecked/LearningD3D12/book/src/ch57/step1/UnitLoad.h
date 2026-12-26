#pragma once

#include "BusyWork.h"
#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <string_view>

// GPUの、狙ったユニットだけを忙しくする負荷。GPU Traceの読み方を、答えの分かっている場面で確かめるために使う。
class UnitLoad
{
public:
    enum class Kind
    {
        Math,      // 計算。SM
        Cache,     // 狭い範囲を読む。SMの中のL1
        Memory,    // 広い範囲を読む。L2とVRAM
        Fill,      // 塗り重ねる。ROP
        Triangles, // 小さな三角形を捨てる。PDとVPC
    };
    static constexpr std::array Names{"計算", "キャッシュ", "VRAM", "塗り重ね", "三角形"};

    explicit UnitLoad(const Device& device);

    // amountに比例した量の仕事を、記録する。
    void Record(ID3D12GraphicsCommandList* list, Kind kind, UINT amount) const;

    // amountが1のときの、仕事の数。計算では繰り返し、読み取りでは16バイトの読み取り、
    // 塗り重ねでは画素、三角形では三角形を数える。
    static std::uint64_t WorkCount(Kind kind);

    // 塗り重ねる描画先を、RGBA16F（1画素8バイト）にするか、RGBA8（4バイト）にするか。
    bool halfFloat = true;

private:
    BusyWork math_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> memorySignature_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> memoryPipeline_;
    Microsoft::WRL::ComPtr<ID3D12Resource> source_; // 中身は使わない。読む時間だけを見る
    Microsoft::WRL::ComPtr<ID3D12Resource> result_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> drawSignature_; // 何も渡さない
    Microsoft::WRL::ComPtr<ID3D12PipelineState> trianglePipeline_;

    // 形式ごとの、描画先とPSO。0番がRGBA8、1番がRGBA16F。
    struct Target
    {
        Microsoft::WRL::ComPtr<ID3D12PipelineState> fillPipeline;
        Microsoft::WRL::ComPtr<ID3D12Resource> texture; // いつも、描画先のレイアウトにしておく
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> view;
    };
    std::array<Target, 2> targets_;
};
