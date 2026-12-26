#include "Cube.hlsli"

// 描くたびに変わる小さな値。アプリのCubeConstantsと、同じ順に並べる。
struct CubeConstants
{
    float4x4 world;
};
ConstantBuffer<CubeConstants> Object : register(b0);

// フレームの間は変わらない値。アプリのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    float4x4 viewProjection;
};
ConstantBuffer<FrameConstants> Frame : register(b1);

Varyings main(float3 position : POSITION)
{
    Varyings output;
    const float4 world = mul(float4(position, 1.0), Object.world);
    output.position = mul(world, Frame.viewProjection);
    output.color = position + 0.5; // 角の位置を、そのまま色にする
    return output;
}
