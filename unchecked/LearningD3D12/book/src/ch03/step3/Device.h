#pragma once

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

// 機能ごとの対応。値が大きいほど、対応する範囲が広い。
struct DeviceFeatures
{
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    D3D_SHADER_MODEL shaderModel = D3D_SHADER_MODEL_5_1;
    D3D12_RAYTRACING_TIER raytracingTier = D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
    D3D12_MESH_SHADER_TIER meshShaderTier = D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
    bool enhancedBarriers = false;
};

class Device
{
public:
    Device();
    ~Device();

    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    ID3D12Device16* Get() const { return device_.Get(); }
    const DeviceFeatures& Features() const { return features_; }
    IDXGIFactory6* Factory() const { return factory_.Get(); }

private:
    void SelectAdapter();
    void QueryFeatures();
    void RequireFeatures() const;

    Microsoft::WRL::ComPtr<IDXGIFactory6> factory_;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter_;
    Microsoft::WRL::ComPtr<ID3D12Device16> device_;
    DeviceFeatures features_;
    DWORD debugCookie_ = 0;
};
