#pragma once

#include "DumpOptions.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <source_location>
#include <string_view>

// 機能ごとの対応。値が大きいほど、対応する範囲が広い。
struct DeviceFeatures
{
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    D3D_SHADER_MODEL shaderModel = D3D_SHADER_MODEL_5_1;
    D3D12_RAYTRACING_TIER raytracingTier = D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
    D3D12_MESH_SHADER_TIER meshShaderTier = D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
    bool meshShaderCounts = false; // メッシュシェーダーの回数を、GPUが数えられる
    bool workGraphs = false; // ワークグラフを使えるか
    bool actuallyReorders = false; // MaybeReorderThreadで、本当に並べ替えるか
    bool typedUavLoad = false; // 16ビットの色も、書く先から読める
    bool enhancedBarriers = false;
    bool uma = false;           // CPUとGPUが同じメモリを使う
    D3D12_RESOURCE_HEAP_TIER heapTier = D3D12_RESOURCE_HEAP_TIER_1; // 2なら、1つのヒープに何でも置ける
    D3D12_TILED_RESOURCES_TIER tiledResourcesTier = D3D12_TILED_RESOURCES_TIER_NOT_SUPPORTED;
    bool gpuUploadHeap = false; // CPUからVRAMへ直接書ける
    D3D12_RESOURCE_BINDING_TIER bindingTier = D3D12_RESOURCE_BINDING_TIER_1;
    bool waveOps = false;       // シェーダーでウェーブの命令を使える
    UINT waveLaneCount = 0;     // ウェーブの幅の最小値
    D3D12_FEATURE_DATA_DUMP_FILE dumpFile{};
    bool debugBreakHalt = false; // DebugBreakで、シェーダーを止められる
};

// デバイスを作るときに決める設定。
struct DeviceOptions
{
#ifdef _DEBUG
    bool dred = true;
#else
    bool dred = false; // 負荷があるので、頼まれたときだけ使う
#endif
    DumpOptions dump;
    bool aftermath = false; // Nsight Aftermathを使う
};

class Device
{
public:
    explicit Device(const DeviceOptions& options = {});
    ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    ID3D12Device16* Get() const { return device_.Get(); }
    const DeviceFeatures& Features() const { return features_; }
    IDXGIFactory6* Factory() const { return factory_.Get(); }

    // VRAMの状況。budgetは、このアプリが使ってよいとOSが決めた量。ほかのアプリの都合で、いつでも変わる。
    struct VideoMemory
    {
        UINT64 usage = 0;
        UINT64 budget = 0;
    };
    VideoMemory QueryVideoMemory() const;

    // GPUの周波数を、下げて固定する。プロセスを終えると元に戻る。開発者モードでなければ、何もせずfalseを返す。
    bool HoldClocks() const;

    // PSOを作った結果を、OSとドライバーがためておく働きを止める。計測のために使う。止められなければfalseを返す。
    bool DisableShaderCaches() const;

    // デバイスを使う呼び出しの結果を調べる。デバイスが失われていたら、手がかりを記録してから投げる。
    void Check(HRESULT hr, std::string_view api,
               const std::source_location& where = std::source_location::current()) const;

    // デバイスを、わざと失わせる。GPUは止めない。失った後の動きを確かめるために使う。
    void Remove() const { device_->RemoveDevice(); }

    // 結果を返さない呼び出しのために、フレームごとに呼ぶ。
    void CheckRemoved(const std::source_location& where = std::source_location::current()) const;

private:
    void SelectAdapter();
    void QueryFeatures();
    void RequireFeatures() const;

    Microsoft::WRL::ComPtr<IDXGIFactory6> factory_;
    Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter_;
    Microsoft::WRL::ComPtr<ID3D12Device16> device_;
    DeviceFeatures features_;
    DWORD debugCookie_ = 0;
};
