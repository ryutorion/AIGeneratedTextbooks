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
    float2 scale;
    float2 offset;
};
ConstantBuffer<ShapeConstants> Constants : register(b0);

Varyings main(Vertex input)
{
    Varyings output;
    output.position = float4(input.position * Constants.scale + Constants.offset, 0.0, 1.0);
    output.color = input.color;
    return output;
}
