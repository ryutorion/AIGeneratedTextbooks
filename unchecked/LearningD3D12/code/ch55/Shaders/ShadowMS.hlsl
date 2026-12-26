#include "Meshlet.hlsli"

// 影では、奥行きだけが要る。
struct ShadowVaryings
{
    float4 position : SV_Position;
};

[outputtopology("triangle")]
[numthreads(128, 1, 1)]
void main(uint group : SV_GroupID, uint id : SV_GroupThreadID, in payload Selection selection,
          out vertices ShadowVaryings vertices[MaxVertices], out indices uint3 triangles[MaxTriangles])
{
    const Meshlet meshlet = Meshlets[FindMeshlet(selection, group)];
    SetMeshOutputCounts(meshlet.vertexCount, meshlet.triangleCount); // 書く前に、1回だけ呼ぶ
    if (id < meshlet.vertexCount)
    {
        const float4 world = mul(float4(LoadVertex(meshlet, id).position, 1.0), Objects[Draw.object].world);
        vertices[id].position = mul(world, Frame.lightViewProjection);
    }
    if (id < meshlet.triangleCount)
    {
        triangles[id] = LoadTriangle(meshlet, id);
    }
}
