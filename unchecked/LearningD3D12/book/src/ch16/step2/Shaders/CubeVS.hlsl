#include "Cube.hlsli"

// 描くたびに変わる小さな値。アプリのCubeConstantsと、同じ順に並べる。
struct CubeConstants
{
    float4x4 transform;
};
ConstantBuffer<CubeConstants> Object : register(b0);

Varyings main(float3 position : POSITION)
{
    Varyings output;
    output.position = mul(float4(position, 1.0), Object.transform);
    output.color = position + 0.5; // 角の位置を、そのまま色にする
    return output;
}
