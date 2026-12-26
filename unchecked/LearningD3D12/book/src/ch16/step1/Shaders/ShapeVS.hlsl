#include "Shape.hlsli"

// 頂点バッファーから届く、1頂点分の値。
struct Vertex
{
    float2 position : POSITION;
    float3 color : COLOR;
};

// 描くたびに変わる小さな値。アプリのShapeConstantsと、同じ順に並べる。
struct ShapeConstants
{
    float4x4 transform; // 行優先。-Zprの指定で、C++と同じ並びになる
};
ConstantBuffer<ShapeConstants> Constants : register(b0);

Varyings main(Vertex input)
{
    Varyings output;
    output.position = mul(float4(input.position, 0.0, 1.0), Constants.transform); // 行ベクトルは左
    output.color = input.color;
    return output;
}
