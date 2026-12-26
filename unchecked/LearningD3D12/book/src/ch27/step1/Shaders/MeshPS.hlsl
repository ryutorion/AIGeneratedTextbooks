#include "Brdf.hlsli"
#include "Mesh.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);
Texture2D<float> ShadowMap : register(t2);
SamplerComparisonState ShadowSampler : register(s1);

// 光が届くなら1、さえぎられていれば0。縁では、その間の値になる。
float LightVisibility(float3 worldPosition)
{
    const float4 position = mul(float4(worldPosition, 1.0), Frame.lightViewProjection); // 遠近がないので、wは1
    const float2 uv = position.xy * float2(0.5, -0.5) + 0.5; // NDCの上は、画像の上（v = 0）
    const float depth = saturate(position.z); // 範囲より奥は、いちばん奥として扱う

    // 周りの9か所で比べ、結果を平均する。奥行きのほうを平均しても、影の縁はやわらかくならない。
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            sum += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv, depth, int2(x, y));
        }
    }
    return sum / 9.0;
}

float4 main(Varyings input) : SV_Target0
{
    const ObjectConstants object = Objects[input.object];
    const float3 normal = normalize(input.normal);
    const float3 color = Color.Sample(Sampler, input.uv).rgb * object.color.rgb;

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。影は、直接届く光だけを消す。
    const float received = Frame.lightPower * saturate(dot(normal, Frame.toLight)) * LightVisibility(input.worldPosition);
    return float4(DiffuseBrdf(color) * received + color * Frame.ambient, 1.0);
}
