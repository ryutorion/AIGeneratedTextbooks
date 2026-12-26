#include "Meshlet.hlsli"
#include "MeshletList.hlsli"

StructuredBuffer<ListedMeshlet> List : register(t7);
StructuredBuffer<uint> ListState : register(t8);

// 1つのグループが、一覧の1つを作る。
[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint3 group : SV_GroupID, uint id : SV_GroupThreadID, out vertices Varyings vertices[MaxVertices],
          out indices uint3 triangles[MaxTriangles])
{
    const uint index = group.y * ListRow + group.x;
    const bool isUsed = index < min(ListState[ListCount], MaxListed); // 最後の行には、余りがある
    ListedMeshlet item = (ListedMeshlet)0;
    Meshlet meshlet = (Meshlet)0; // 余りなら、頂点も三角形も0個
    if (isUsed)
    {
        item = List[index];
        meshlet = Meshlets[item.meshlet];
    }
    SetMeshOutputCounts(meshlet.vertexCount, meshlet.triangleCount); // 書く前に、1回だけ呼ぶ
    if (id < meshlet.vertexCount)
    {
        vertices[id] = TransformVertex(LoadVertex(meshlet, id), item.object);
    }
    if (id < meshlet.triangleCount)
    {
        triangles[id] = LoadTriangle(meshlet, id);
    }
}
