// 見える物だけを選び、描く命令を書く。
#include "Scene.hlsli"

// 1つの描画。ExecuteIndirectが、この形のまま読む。CullingのDrawCommandと同じ大きさにする。
struct DrawCommand
{
    uint object; // ルート定数へ
    uint arguments[5]; // 頂点シェーダーなら、DrawIndexedInstancedの引数。メッシュシェーダーなら、DispatchMeshの3つだけ
};

// CullingのPassと同じ番号。
static const uint ShadowPass = 0;
static const uint FirstPass = 1;  // 前のフレームで見えていた物
static const uint SecondPass = 2; // 残りのうち、新しく見えるようになった物

struct CullConstants
{
    uint objectCount;
    uint phase;
    uint hidesOccluded; // 0なら、隠れた物も描く
    uint firstLevel;    // 縮めた深度の、段0の番号
    uint2 pyramidSize;  // 段0の大きさ
    uint levelCount;
    uint usesMeshlets;  // 1なら、メッシュシェーダーで描く
};
ConstantBuffer<CullConstants> Pass : register(b0);
ConstantBuffer<FrameConstants> Frame : register(b1);
StructuredBuffer<ObjectConstants> Objects : register(t0);
StructuredBuffer<MeshInfo> Meshes : register(t1);
RWStructuredBuffer<DrawCommand> Commands : register(u0);
RWStructuredBuffer<uint> Count : register(u1); // 書いた命令の数
RWStructuredBuffer<uint> Seen : register(u2); // 物ごとに、前のフレームで見えたら1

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

// 球が、今までに描いた物の後ろに、完全に隠れているか。迷うときはfalseを返す。
bool IsOccluded(float4 sphere, float4x4 viewProjection)
{
    // 球を囲む箱の8つの角を投影し、画面での範囲と、いちばん手前の奥行きを求める。
    float2 low = 1.0;
    float2 high = 0.0;
    float nearest = 0.0;
    for (uint i = 0; i < 8; ++i)
    {
        const float3 corner = sphere.xyz + sphere.w * (float3(i & 1, (i >> 1) & 1, i >> 2) * 2.0 - 1.0);
        const float4 position = mul(float4(corner, 1.0), viewProjection);
        if (position.z >= position.w) // 近い面より手前。画面のどこまで広がるか分からない
        {
            return false;
        }
        const float3 ndc = position.xyz / position.w;
        const float2 uv = ndc.xy * float2(0.5, -0.5) + 0.5;
        low = min(low, uv);
        high = max(high, uv);
        nearest = max(nearest, ndc.z); // Reversed-Zでは、大きいほど手前
    }
    low = saturate(low);
    high = saturate(high);

    // 範囲が、縦も横も1画素以下になる段を選ぶ。すると、2×2画素で必ず覆える。
    const float2 size = (high - low) * Pass.pyramidSize;
    const uint level = min(uint(ceil(log2(max(max(size.x, size.y), 1.0)))), Pass.levelCount - 1);
    const int2 last = max(int2(Pass.pyramidSize >> level), 1) - 1;
    const int2 a = min(int2(low * (last + 1)), last);
    const int2 b = min(int2(high * (last + 1)), last);
    const RWTexture2D<float> depth = ResourceDescriptorHeap[NonUniformResourceIndex(Pass.firstLevel + level)];
    const float farthest = min(min(depth[a], depth[b]), min(depth[int2(a.x, b.y)], depth[int2(b.x, a.y)]));
    return nearest < farthest;
}

[numthreads(64, 1, 1)]
void main(uint id : SV_DispatchThreadID)
{
    if (id >= Pass.objectCount)
    {
        return;
    }
    const bool usesSeen = Pass.hidesOccluded && Pass.phase != ShadowPass;
    const bool wasSeen = usesSeen && Seen[id] != 0;
    if (Pass.phase == FirstPass && usesSeen && !wasSeen)
    {
        return; // 2回目で調べる
    }

    const ObjectConstants object = Objects[id];
    const MeshInfo mesh = Meshes[object.mesh];
    const float4 sphere = WorldSphere(object, mesh);
    const float4x4 viewProjection = Pass.phase == ShadowPass ? Frame.lightViewProjection : Frame.viewProjection;
    bool visible = IsInView(sphere, viewProjection);
    if (Pass.phase == SecondPass)
    {
        visible = visible && !IsOccluded(sphere, viewProjection);
        Seen[id] = visible; // 次のフレームの1回目で使う
        visible = visible && !wasSeen; // 1回目で、もう描いた
    }
    if (!visible)
    {
        return;
    }

    uint slot;
    InterlockedAdd(Count[0], 1, slot); // 書く場所を、1つもらう
    DrawCommand command = {id, mesh.indexCount, 1, mesh.firstIndex, asuint(mesh.baseVertex), 0};
    if (Pass.usesMeshlets)
    {
        command.arguments[0] = mesh.meshletCount; // グループの数。1つのグループが、1つのメッシュレットを作る
        command.arguments[1] = 1;
        command.arguments[2] = 1;
    }
    Commands[slot] = command;
}
