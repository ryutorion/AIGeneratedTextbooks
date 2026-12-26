#include "Mesh.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);

float4 main(Varyings input) : SV_Target0
{
    const float3 normal = normalize(input.normal);
    const float3 color = Color.Sample(Sampler, input.uv).rgb;

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。
    const float facing = saturate(dot(normal, Frame.toLight));
    return float4(color * (Frame.ambient + Frame.lightPower * facing), 1.0);
}
