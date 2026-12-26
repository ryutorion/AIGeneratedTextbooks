// 写るメッシュレットだけを選ぶ、増幅シェーダー。IS_SHADOWがあれば、光の側から見る。
#include "Meshlet.hlsli"

groupshared Selection Selected; // メッシュシェーダーへ渡す値
groupshared uint VisibleBits;   // 写る物のビットを、32個のスレッドで集める

[numthreads(MeshletsPerGroup, 1, 1)]
void main(uint group : SV_GroupID, uint id : SV_GroupThreadID)
{
    const ObjectConstants object = Objects[Draw.object];
    const MeshInfo mesh = Meshes[object.mesh];
    const uint index = group * MeshletsPerGroup + id;
    if (id == 0)
    {
        Selected.firstMeshlet = mesh.firstMeshlet + group * MeshletsPerGroup;
        VisibleBits = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    if (index < mesh.meshletCount)
    {
        if (IsMeshletVisible(Meshlets[mesh.firstMeshlet + index], object.world))
        {
            InterlockedOr(VisibleBits, 1u << id);
        }
    }
    GroupMemoryBarrierWithGroupSync();

    // 集め終わってから、渡す値に写す。渡す値へ直接InterlockedOrすると、0のままになる環境があった。
    if (id == 0)
    {
        Selected.mask = VisibleBits;
    }
    GroupMemoryBarrierWithGroupSync();
    DispatchMesh(countbits(Selected.mask), 1, 1, Selected);
}
