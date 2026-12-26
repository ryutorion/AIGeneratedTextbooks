#include "Meshlet.hlsli"

// 1つのグループが、増幅シェーダーが選んだメッシュレットの1つを作る。
[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint group : SV_GroupID, uint id : SV_GroupThreadID, in payload Selection selection,
          out vertices Varyings vertices[MaxVertices], out indices uint3 triangles[MaxTriangles])
{
    const Meshlet meshlet = Meshlets[FindMeshlet(selection, group)];
    SetMeshOutputCounts(meshlet.vertexCount, meshlet.triangleCount); // 書く前に、1回だけ呼ぶ
    if (id < meshlet.vertexCount)
    {
        vertices[id] = TransformVertex(LoadVertex(meshlet, id), Draw.object);
    }
    if (id < meshlet.triangleCount)
    {
        triangles[id] = LoadTriangle(meshlet, id);
    }
}
