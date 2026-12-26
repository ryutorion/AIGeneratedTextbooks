#include "Mesh.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);

float4 main(Varyings input) : SV_Target0
{
    const ObjectConstants object = Objects[input.object];
    const float3 normal = normalize(input.normal);
    const float3 color = Color.Sample(Sampler, input.uv).rgb * object.color.rgb;

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。
    const float facing = saturate(dot(normal, Frame.toLight));
    const float3 diffuse = color * (Frame.ambient + Frame.lightPower * facing);

    // 光の向きと目の向きの、ちょうど中間が法線に近いほど、鏡のように反射した光が目に届く。
    const float3 toEye = normalize(Frame.cameraPosition - input.worldPosition);
    const float3 halfway = normalize(Frame.toLight + toEye);
    const float highlight = pow(saturate(dot(normal, halfway)), object.shininess);
    const float specular = object.specular * Frame.lightPower * highlight * (facing > 0.0 ? 1.0 : 0.0);

    return float4(diffuse + specular, 1.0);
}
