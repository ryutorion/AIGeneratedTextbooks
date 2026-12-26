// 写る物だけを選び、描く命令を書く。
#include "Scene.hlsli"

// 1つの描画。CullingのDrawCommandと、同じ順に並べる。ExecuteIndirectが、この形のまま読む。
struct DrawCommand
{
    uint object; // ルート定数へ
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int baseVertex;
    uint firstInstance;
};

struct CullConstants
{
    uint objectCount;
    uint isShadow; // 1なら、光の側から見る
};
ConstantBuffer<CullConstants> Pass : register(b0);
ConstantBuffer<FrameConstants> Frame : register(b1);
StructuredBuffer<ObjectConstants> Objects : register(t0);
StructuredBuffer<MeshInfo> Meshes : register(t1);
RWStructuredBuffer<DrawCommand> Commands : register(u0);
RWStructuredBuffer<uint> Count : register(u1); // 書いた命令の数

// 物を囲む球。ワールド空間。
float4 WorldSphere(ObjectConstants object, MeshInfo mesh)
{
    const float3 center = mul(float4(mesh.center, 1.0), object.world).xyz;
    // 縦横で違う倍率なら、いちばん大きい物に合わせる。
    const float scale = max(length(object.world[0].xyz), max(length(object.world[1].xyz), length(object.world[2].xyz)));
    return float4(center, mesh.radius * scale);
}

// 球が、写る範囲に少しでも入っているか。Visibility.hのIsSphereVisibleと同じ計算。
bool IsInView(float4 sphere, float4x4 viewProjection)
{
    const float4x4 columns = transpose(viewProjection);
    const float4 planes[5] = {
        columns[3] + columns[0], columns[3] - columns[0], columns[3] + columns[1],
        columns[3] - columns[1], columns[3] - columns[2],
    };
    for (int i = 0; i < 5; ++i)
    {
        if (dot(planes[i], float4(sphere.xyz, 1.0)) < -sphere.w * length(planes[i].xyz))
        {
            return false;
        }
    }
    return true;
}

[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    if (id >= Pass.objectCount)
    {
        return;
    }
    const ObjectConstants object = Objects[id];
    const MeshInfo mesh = Meshes[object.mesh];
    const float4x4 viewProjection = Pass.isShadow ? Frame.lightViewProjection : Frame.viewProjection;
    if (!IsInView(WorldSphere(object, mesh), viewProjection))
    {
        return;
    }

    uint slot;
    InterlockedAdd(Count[0], 1, slot); // 書く場所を、1つもらう
    const DrawCommand command = {id, mesh.indexCount, 1, mesh.firstIndex, mesh.baseVertex, 0};
    Commands[slot] = command;
}
