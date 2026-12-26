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
