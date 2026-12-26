// 物を選ぶ処理と、メッシュレットを選ぶ処理を、1つのワークグラフにする。
#include "SelectMeshlet.hlsli"

// 始まりのノードへ、CPUが渡すレコード。
struct ObjectsRecord
{
    uint groups : SV_DispatchGrid; // 動かすグループの数
};

// 選んだ物を、次のノードへ渡すレコード。
struct MeshletsRecord
{
    uint groups : SV_DispatchGrid;
    uint object;
};
static const uint MaxMeshletGroups = 32; // 1つの物で動かすグループの上限。32倍が、GeometryPool::MaxMeshlets

[Shader("node")]
[NodeLaunch("broadcasting")]
[NodeIsProgramEntry]
[NodeMaxDispatchGrid(128, 1, 1)] // Culling::MaxObjects ÷ 64
[NumThreads(64, 1, 1)]
void SelectObjects(DispatchNodeInputRecord<ObjectsRecord> input, uint id : SV_DispatchThreadID,
                   [MaxRecords(64)] NodeOutput<MeshletsRecord> SelectMeshletsOfObject)
{
    const bool visible = SelectObject(id);
    // 要らないスレッドも、0個として必ず呼ぶ。
    ThreadNodeOutputRecords<MeshletsRecord> output =
        SelectMeshletsOfObject.GetThreadNodeOutputRecords(visible ? 1 : 0);
    if (visible)
    {
        InterlockedAdd(Count[0], 1);
        const uint count = Meshes[Objects[id].mesh].meshletCount;
        output.Get().groups = min((count + MeshletsPerGroup - 1) / MeshletsPerGroup, MaxMeshletGroups);
        output.Get().object = id;
    }
    output.OutputComplete(); // ここで、次のノードが動けるようになる
}

[Shader("node")]
[NodeLaunch("broadcasting")]
[NodeMaxDispatchGrid(MaxMeshletGroups, 1, 1)]
[NumThreads(MeshletsPerGroup, 1, 1)]
void SelectMeshletsOfObject(DispatchNodeInputRecord<MeshletsRecord> input, uint id : SV_DispatchThreadID)
{
    SelectMeshlet(input.Get().object, id);
}
