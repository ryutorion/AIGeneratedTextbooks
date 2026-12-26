#include "Shape.hlsli"

// 頂点バッファーから届く、1頂点分の値。
struct Vertex
{
    float2 position : POSITION;
    float3 color : COLOR;
};

Varyings main(Vertex input)
{
    Varyings output;
    output.position = float4(input.position, 0.0, 1.0);
    output.color = input.color;
    return output;
}
