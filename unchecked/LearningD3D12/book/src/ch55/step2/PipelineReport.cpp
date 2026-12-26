#include "PipelineReport.h"

#include "Files.h"
#include "Log.h"
#include "MaterialShow.h"
#include "MeshRenderer.h"
#include "PipelineBuilder.h"
#include "PipelineLibrary.h"

#include <windows.h>
#include <d3d12.h>

#include <array>
#include <filesystem>

void ReportPipelines(const Device& device)
{
    D3D12_FEATURE_DATA_SHADER_CACHE cache{};
    device.Check(device.Get()->CheckFeatureSupport(D3D12_FEATURE_SHADER_CACHE, &cache, sizeof(cache)),
                 "CheckFeatureSupport(D3D12_FEATURE_SHADER_CACHE)");
    const auto has = [&cache](D3D12_SHADER_CACHE_SUPPORT_FLAGS flag)
    { return (cache.SupportFlags & flag) ? "対応" : "非対応"; };
    Log("  PSOのライブラリ      : {}", has(D3D12_SHADER_CACHE_SUPPORT_LIBRARY));
    Log("  OSのキャッシュ、メモリ: {}", has(D3D12_SHADER_CACHE_SUPPORT_AUTOMATIC_INPROC_CACHE));
    Log("  OSのキャッシュ、SSD  : {}", has(D3D12_SHADER_CACHE_SUPPORT_AUTOMATIC_DISK_CACHE));
    Log("  ドライバーのキャッシュ: {}", has(D3D12_SHADER_CACHE_SUPPORT_DRIVER_MANAGED_CACHE));

    constexpr std::array formats{DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                 DXGI_FORMAT_R8G8B8A8_UNORM}; // SceneRendererと同じ
    const MeshRenderer meshes(device, formats, DXGI_FORMAT_D32_FLOAT);
    MaterialShow materials(device, meshes);
    for (const std::size_t threads : {1, 2, 4, 8, 16})
    {
        PipelineBuilder builder(threads);
        Log("  スレッド{}個", threads);
        materials.CreateAll(builder, nullptr);
        materials.RemoveAll();
    }

    const std::filesystem::path path = ExecutableFolder() / L"pipelines-report.bin";
    std::filesystem::remove(path);
    PipelineBuilder builder(1);
    for (const char* title : {"ファイルに残す", "ファイルから取り出す"})
    {
        Log("  {}、スレッド1個", title);
        PipelineLibrary library(device, path);
        materials.CreateAll(builder, &library);
        library.Save();
        materials.RemoveAll();
    }
}
