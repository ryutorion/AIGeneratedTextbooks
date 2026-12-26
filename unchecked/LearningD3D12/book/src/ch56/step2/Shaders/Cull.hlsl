// 見える物だけを選び、描く命令を書く。
#include "CullObject.hlsli"

// 1つの命令。ExecuteIndirectが、この形のまま読む。CullingのDrawCommandと同じ大きさにする。
struct DrawCommand
{
    uint object; // ルート定数へ
    uint arguments[5]; // 頂点シェーダーなら、DrawIndexedInstancedの引数。メッシュシェーダーなら、DispatchMeshの3つだけ
};

RWStructuredBuffer<DrawCommand> Commands : register(u0);

[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    if (!SelectObject(id))
    {
        return;
    }
    uint slot;
    InterlockedAdd(Count[0], 1, slot); // 書く場所を、1つもらう
    const MeshInfo mesh = Meshes[Objects[id].mesh];
    DrawCommand command = {id, mesh.indexCount, 1, mesh.firstIndex, asuint(mesh.baseVertex), 0};
    if (Pass.usesMeshlets)
    {
        command.arguments[0] = (mesh.meshletCount + MeshletsPerGroup - 1) / MeshletsPerGroup; // グループの数
        command.arguments[1] = 1;
        command.arguments[2] = 1;
    }
    Commands[slot] = command;
}
