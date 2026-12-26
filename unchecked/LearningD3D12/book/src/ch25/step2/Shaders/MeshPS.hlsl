#include "Mesh.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);
Texture2D<float> ShadowMap : register(t2);
SamplerComparisonState ShadowSampler : register(s1);

// 光が届くなら1、さえぎられていれば0。
float LightVisibility(float3 worldPosition)
{
    const float4 position = mul(float4(worldPosition, 1.0), Frame.lightViewProjection); // 遠近がないので、wは1
    const float2 uv = position.xy * float2(0.5, -0.5) + 0.5; // NDCの上は、画像の上（v = 0）
    const float depth = saturate(position.z); // 範囲より奥は、いちばん奥として扱う
    return ShadowMap.SampleCmpLevelZero(ShadowSampler, uv, depth);
}

float4 main(Varyings input) : SV_Target0
{
    const ObjectConstants object = Objects[input.object];
    const float3 normal = normalize(input.normal);
    const float3 color = Color.Sample(Sampler, input.uv).rgb * object.color.rgb;

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。
    const float facing = saturate(dot(normal, Frame.toLight));
    const float light = Frame.lightPower * LightVisibility(input.worldPosition); // 影は、直接届く光だけを消す
    const float3 diffuse = color * (Frame.ambient + light * facing);

    // 光の向きと目の向きの、ちょうど中間が法線に近いほど、鏡のように反射した光が目に届く。
    const float3 toEye = normalize(Frame.cameraPosition - input.worldPosition);
    const float3 halfway = normalize(Frame.toLight + toEye);
    const float highlight = pow(saturate(dot(normal, halfway)), object.shininess);
    const float specular = object.specular * light * highlight * (facing > 0.0 ? 1.0 : 0.0);

    return float4(diffuse + specular, 1.0);
}
