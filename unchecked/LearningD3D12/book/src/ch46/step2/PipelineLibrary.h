#pragma once

#include "Device.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

// ドライバーが変換したPSOを、アプリのファイルに残す。名前で出し入れする。
class PipelineLibrary
{
public:
    // ファイルがないか、GPUやドライバーが変わっていれば、空から始める。
    PipelineLibrary(const Device& device, std::filesystem::path path);

    // あれば取り出し、なければ作って加える。違う名前なら、同時に呼んでもよい。
    Microsoft::WRL::ComPtr<ID3D12PipelineState> Get(const std::wstring& name,
                                                    const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc);

    // 加えた物があれば、ファイルに書く。
    void Save();

    std::size_t CreatedCount() const { return created_; } // 残っていなくて、作った数

private:
    const Device& device_;
    std::filesystem::path path_;
    std::vector<std::byte> bytes_; // library_が読み続けるので、先に宣言する
    Microsoft::WRL::ComPtr<ID3D12PipelineLibrary> library_;
    std::atomic<std::size_t> created_ = 0;
};
