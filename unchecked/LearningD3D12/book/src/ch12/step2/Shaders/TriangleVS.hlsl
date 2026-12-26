#include "Triangle.hlsli"

// 頂点の数だけ呼ばれる。idは0、1、2。
Varyings main(uint id : SV_VertexID)
{
    // 画面の中央が(0, 0)、右上が(1, 1)。時計回りに並べる。
    static const float2 Positions[3] = {float2(0.0, 0.5), float2(0.5, -0.5), float2(-0.5, -0.5)};
    static const float3 Colors[3] = {float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1)};

    Varyings output;
    output.position = float4(Positions[id], 0.0, 1.0);
    output.color = Colors[id];
    return output;
}
