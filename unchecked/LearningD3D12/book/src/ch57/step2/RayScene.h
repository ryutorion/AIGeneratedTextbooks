#pragma once

#include "CommandContext.h"
#include "CommandQueue.h"
#include "DescriptorHeap.h"
#include "Device.h"
#include "Mesh.h"
#include "ObjectList.h"
#include "UploadRing.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <vector>

// レイを当てるための場面。
class RayScene
{
public:
    // 当たったときに動かすシェーダーの組。シェーダーテーブルの、この順に並べる。
    enum HitGroup : UINT
    {
        SurfaceHit,
        MirrorHit, // なめらかで、ほかの物を映す
        BushHit,   // 穴があるので、当たりかどうかをシェーダーが決める
    };

    // 形ごとに、三角形を探すための木（BLAS）を作り、余ったメモリを詰める。終わるまで待つ。
    RayScene(const Device& device, CommandQueue& queue, CommandContext& commands, DescriptorHeap& descriptors,
             const GeometryPool& geometry);

    // レイが当たる相手を選ぶビット。Shading.hlsliと同じ値。
    static constexpr UINT SolidMask = 1;
    static constexpr UINT BushMask = 2;       // 目に見える茂み
    static constexpr UINT BushShadowMask = 4; // 影だけを落とす、同じ形の茂み

    // 置く物の並び。
    struct Instances
    {
        D3D12_GPU_VIRTUAL_ADDRESS address = 0;
        UINT count = 0;
    };
    // どの形を、どこに置くかを、GPUへ渡す。記録の前に、1つのスレッドから呼ぶ。
    // bushは、目に見える茂みのBLAS。bushShadowは、影を落とす茂みのBLAS。
    Instances Write(UploadRing& uploads, const ObjectList& objects, D3D12_GPU_VIRTUAL_ADDRESS bush,
                    D3D12_GPU_VIRTUAL_ADDRESS bushShadow) const;

    // 物を探すための木（TLAS）を、始めから作り直す。終わると、シェーダーからレイを当てられる。
    void Build(ID3D12GraphicsCommandList10* list, const Instances& instances) const;

    // TLASのビューの番号。
    UINT Index() const { return view_.Index(); }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> meshes_;         // すべてのBLAS
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> meshAddresses_; // 形の番号の順
    Microsoft::WRL::ComPtr<ID3D12Resource> scene_;          // TLAS
    Microsoft::WRL::ComPtr<ID3D12Resource> sceneScratch_;
    DescriptorRange view_;
};
