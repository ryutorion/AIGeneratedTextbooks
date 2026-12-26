#include "Transform.hlsli"

// 1つのメッシュレット。アプリのMeshletと、同じ順に並べる。
struct Meshlet
{
    uint firstVertex; // MeshletVerticesの何番目からか
    uint vertexCount;
    uint firstTriangle; // MeshletTrianglesの何番目からか
    uint triangleCount;
    float3 center; // 全体を囲む球。モデルの座標
    float radius;
    float3 axis; // 三角形の向きの、平均
    float cutoff;
};
static const uint MaxVertices = 64;
static const uint MaxTriangles = 126;

StructuredBuffer<Vertex> Vertices : register(t2);
StructuredBuffer<MeshInfo> Meshes : register(t3);
StructuredBuffer<Meshlet> Meshlets : register(t4);
StructuredBuffer<uint> MeshletVertices : register(t5);
StructuredBuffer<uint> MeshletTriangles : register(t6);

// メッシュレットの中のi番目の頂点。
Vertex LoadVertex(Meshlet meshlet, uint i)
{
    return Vertices[MeshletVertices[meshlet.firstVertex + i]];
}

// メッシュレットの中のi番目の三角形。8ビットずつ入った、3つの番号を取り出す。
uint3 LoadTriangle(Meshlet meshlet, uint i)
{
    const uint packed = MeshletTriangles[meshlet.firstTriangle + i];
    return uint3(packed, packed >> 8, packed >> 16) & 0xff;
}

// 増幅シェーダーから、メッシュシェーダーへ渡す値。小さいほど速い。
struct Selection
{
    uint firstMeshlet; // 調べた範囲の先頭
    uint mask;         // 写る物のビットが1
};

// maskで1になっているビットのうち、index番目の物が表すメッシュレット。
uint FindMeshlet(Selection selection, uint index)
{
    uint mask = selection.mask;
    for (uint i = 0; i < index; ++i)
    {
        mask &= mask - 1; // いちばん下の1を消す
    }
    return selection.firstMeshlet + firstbitlow(mask);
}

// ワールド空間の向きを、モデルの座標に戻す。長さは変わる。
float3 ToModelDirection(float3 direction, float3x3 world)
{
    // 余因子行列の転置を行列式で割ると、逆行列になる。向きだけが要るので、割らない。行列式は正とする。
    const float3x3 cofactor = {cross(world[1], world[2]), cross(world[2], world[0]), cross(world[0], world[1])};
    return mul(cofactor, direction);
}

// すべての三角形が、裏を向いているか。
bool FacesAway(Meshlet meshlet, float4x4 world)
{
#ifdef IS_SHADOW
    // 光は平行なので、どこから見ても同じ向き。
    const float3 direction = normalize(ToModelDirection(-Frame.toLight, (float3x3)world));
    return dot(direction, meshlet.axis) >= meshlet.cutoff;
#else
    const float determinant = dot(world[0].xyz, cross(world[1].xyz, world[2].xyz));
    const float3 eye = ToModelDirection(Frame.cameraPosition - world[3].xyz, (float3x3)world) / determinant;
    const float3 toCenter = meshlet.center - eye;
    return dot(toCenter, meshlet.axis) >= meshlet.cutoff * length(toCenter) + meshlet.radius;
#endif
}

// メッシュレットが、写るかもしれないか。IS_SHADOWがあれば、光の側から見る。
bool IsMeshletVisible(Meshlet meshlet, float4x4 world)
{
#ifdef IS_SHADOW
    const float4x4 viewProjection = Frame.lightViewProjection;
#else
    const float4x4 viewProjection = Frame.viewProjection;
#endif
    return IsInView(WorldSphere(meshlet.center, meshlet.radius, world), viewProjection) && !FacesAway(meshlet, world);
}
