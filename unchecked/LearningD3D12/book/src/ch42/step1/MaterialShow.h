#pragma once

#include "Mesh.h"
#include "MeshRenderer.h"
#include "ReleaseQueue.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <vector>

// 材質の見本。32種類の球が、1つずつ現れる。種類ごとに、違うPSOが要る。
class MaterialShow
{
public:
    static constexpr std::size_t Count = 32; // FEATURESの組み合わせの数

    explicit MaterialShow(const MeshRenderer& meshes);

    // 最初から見せ直す。PSOも作り直す。
    void Start(ReleaseQueue& releases);

    // フレームごとに1回、Drawの前に呼ぶ。
    void Update(UploadRing& uploads);

    // MeshRendererのBeginの後で呼ぶ。
    void Draw(ID3D12GraphicsCommandList* list, const Mesh& sphere, D3D12_GPU_DESCRIPTOR_HANDLE texture) const;

private:
    struct Material
    {
        std::vector<std::byte> shader;
        Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline; // まだ作っていなければ、空
    };

    const MeshRenderer& meshes_;
    std::array<Material, Count> materials_;
    std::size_t visible_ = 0; // 現れた数
    unsigned frame_ = 0;
    bool running_ = false;
    D3D12_GPU_VIRTUAL_ADDRESS objects_ = 0;
};
