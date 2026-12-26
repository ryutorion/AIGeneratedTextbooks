#include "Brdf.hlsli"
#include "Mesh.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);
Texture2D<float> ShadowMap : register(t2);
SamplerComparisonState ShadowSampler : register(s1);
TextureCube<float4> Irradiance : register(t3); // その向きの面に集まる光÷π
TextureCube<float4> BlurredSky : register(t4); // 段が進むほど、粗い面に映る景色
Texture2D<float2> BrdfTable : register(t5); // 周りの光のうち、反射して目に届く割合
SamplerState LinearClamp : register(s2);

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

    const float3 toEye = normalize(Frame.cameraPosition - input.worldPosition);
    const float3 halfway = normalize(Frame.toLight + toEye); // この向きの小さな鏡だけが、光を目へ返す

    const float normalLight = saturate(dot(normal, Frame.toLight));
    const float normalEye = max(dot(normal, toEye), 1e-4); // 補間した法線では、縁でわずかに負になる
    const float normalHalfway = saturate(dot(normal, halfway));
    const float eyeHalfway = saturate(dot(toEye, halfway));

    // 0にすると、光の点が限りなく小さく明るくなり、描画先の上限を超える。
    const float roughness = max(object.roughness, 0.089);
    const float alpha = roughness * roughness;

    const float3 f0 = lerp(0.04, color, object.metallic); // 金属でない物は、ほぼ4%
    const float3 reflected = Fresnel(eyeHalfway, f0);
    const float3 specular = Distribution(normalHalfway, alpha) * Visibility(normalLight, normalEye, alpha) * reflected;

    // 反射した分は、中へ入らない。金属の中へ入った光は、すべて吸収される。
    const float3 albedo = color * (1.0 - object.metallic);
    const float3 diffuse = DiffuseBrdf(albedo) * (1.0 - reflected);

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。影は、直接届く光だけを消す。
    const float received = Frame.lightPower * normalLight * LightVisibility(input.worldPosition);
    // 周りの景色から来る光。影の計算はしていないので、物の下でも弱くならない。
    uint size, height, mipCount;
    BlurredSky.GetDimensions(0, size, height, mipCount);
    const float3 mirrored = reflect(-toEye, normal);
    const float3 sky = BlurredSky.SampleLevel(LinearClamp, mirrored, object.roughness * (mipCount - 1)).rgb;
    const float2 share = BrdfTable.SampleLevel(LinearClamp, float2(normalEye, object.roughness), 0);
    const float3 skyReflected = f0 * share.x + share.y;
    const float3 skyDiffuse = albedo * (1.0 - skyReflected) * Irradiance.SampleLevel(LinearClamp, normal, 0).rgb;
    const float3 ambient = (skyDiffuse + sky * skyReflected) * Frame.environmentPower;
    const float3 result = (diffuse + specular) * received + ambient;
    return float4(min(result, 65000.0), 1.0); // 描画先に書ける最大は、65,504
}
