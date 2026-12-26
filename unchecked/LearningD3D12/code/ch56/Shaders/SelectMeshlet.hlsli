// 写るメッシュレットを、一覧に加える。
#include "CullObject.hlsli"
#include "MeshletList.hlsli"

RWStructuredBuffer<ListedMeshlet> List : register(u3);
RWStructuredBuffer<uint> ListState : register(u4);

// 一緒に動いているスレッドの分を、まとめて加える。1つずつ数を足すより、待ち時間が短い。
void SelectMeshlet(uint object, uint index)
{
    const MeshInfo mesh = Meshes[Objects[object].mesh];
    const uint meshlet = mesh.firstMeshlet + index;
    const bool visible = index < mesh.meshletCount && IsMeshletVisible(Meshlets[meshlet], Objects[object].world);
    const uint count = WaveActiveCountBits(visible);
    if (count == 0)
    {
        return;
    }
    uint first = 0;
    if (WaveIsFirstLane())
    {
        InterlockedAdd(ListState[ListCount], count, first);
        // メッシュシェーダーを何行分動かすか。一覧に入りきる分だけにする。
        InterlockedMax(ListState[ListRows], (min(first + count, MaxListed) + ListRow - 1) / ListRow);
    }
    const uint slot = WaveReadLaneFirst(first) + WavePrefixCountBits(visible);
    if (visible && slot < MaxListed)
    {
        const ListedMeshlet item = {object, meshlet};
        List[slot] = item;
    }
}
