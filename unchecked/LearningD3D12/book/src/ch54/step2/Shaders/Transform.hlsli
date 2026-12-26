#include "Mesh.hlsli"

// 1頂点分の値。アプリのVertexと、同じ順に並べる。
struct Vertex
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

// 法線は、面に直角なまま変換する。縦横で違う倍率の拡大があると、worldを掛けるだけでは傾いてしまう。
float3 TransformNormal(float3 normal, float3x3 world)
{
    // 2つの軸の行き先の外積は、残りの軸に直角な向きになる。逆行列の転置と、向きが同じ。
    const float3x3 cofactor = {cross(world[1], world[2]), cross(world[2], world[0]), cross(world[0], world[1])};
    return normalize(mul(normal, cofactor));
}

// 1つの頂点を、画面へ写す。indexは、Objectsの何番目か。
Varyings TransformVertex(Vertex vertex, uint index)
{
    const ObjectConstants object = Objects[index];
    const float4 world = mul(float4(vertex.position, 1.0), object.world);

    Varyings output;
    output.position = mul(world, Frame.viewProjection);
    output.worldPosition = world.xyz;
    output.normal = TransformNormal(vertex.normal, (float3x3)object.world);
    output.uv = vertex.uv * object.uvScale;
    output.object = index;
    return output;
}
