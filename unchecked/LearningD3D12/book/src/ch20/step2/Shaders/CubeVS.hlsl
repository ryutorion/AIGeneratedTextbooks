#include "Cube.hlsli"

// 頂点バッファーから届く、1頂点分の値。
struct Vertex
{
    float3 position : POSITION;
    float2 uv : TEXCOORD0;
};

// 描くたびに変わる小さな値。アプリのCubeConstantsと、同じ順に並べる。
struct CubeConstants
{
    float4x4 world;
    float uvScale; // 1つの面に、画像を何回並べるか
};
ConstantBuffer<CubeConstants> Object : register(b0);

// フレームの間は変わらない値。アプリのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    float4x4 viewProjection;
};
ConstantBuffer<FrameConstants> Frame : register(b1);

Varyings main(Vertex input)
{
    Varyings output;
    const float4 world = mul(float4(input.position, 1.0), Object.world);
    output.position = mul(world, Frame.viewProjection);
    output.uv = input.uv * Object.uvScale;
    return output;
}
