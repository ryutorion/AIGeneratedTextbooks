#include "Mesh.hlsli"

float4 main(Varyings input) : SV_Target0
{
    return float4(normalize(input.normal) * 0.5 + 0.5, 1.0); // 法線の向きを、色で見る
}
