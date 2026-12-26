#include "Brdf.hlsli"
#include "Mesh.hlsli"

SamplerComparisonState ShadowSampler : register(s1);
SamplerState LinearClamp : register(s2);

// レイが当たる相手を選ぶビット。RaySceneと同じ値。
static const uint SolidMask = 1;
static const uint BushMask = 2;        // 目に見える茂み
static const uint BushShadowMask = 4;  // 影だけを落とす、同じ形の茂み
static const uint VisibleMask = SolidMask | BushMask;

// 光へ向けてレイを飛ばす。何にも当たらなければ1、当たれば0。
float TraceShadow(float3 worldPosition, float3 normal)
{
    RayDesc ray;
    ray.Origin = worldPosition + normal * 0.005; // 自分自身に当たらないよう、少し浮かせる
    ray.Direction = Frame.toLight;
    ray.TMin = 0.0;
    ray.TMax = 1000.0;

    // どれか1つに当たれば、影と決まる。いちばん近い物を探さなくてよい。
#if __SHADER_TARGET_MINOR >= 9
    // 茂みは、不透明度の地図だけで決める。「不明」は、中央の状態とみなす。画像は読まない。
    const uint mask = SolidMask | BushShadowMask;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES |
                 RAY_FLAG_FORCE_OMM_2_STATE,
             RAYQUERY_FLAG_ALLOW_OPACITY_MICROMAPS>
        query;
#else
    // 地図を使えるのは、シェーダーモデル6.9から。材質の見本には、茂みの影を落とさない。
    const uint mask = SolidMask;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES>
        query;
#endif
    const RaytracingAccelerationStructure scene = ResourceDescriptorHeap[Frame.rayScene];
    query.TraceRayInline(scene, RAY_FLAG_NONE, mask, ray);
    query.Proceed(); // シェーダーに聞く相手がいないので、1回で終わる
    return query.CommittedStatus() == COMMITTED_NOTHING ? 1.0 : 0.0;
}

// 光が届くなら1、さえぎられていれば0。縁では、その間の値になる。
float LightVisibility(float3 worldPosition, float3 normal)
{
    if (dot(normal, Frame.toLight) <= 0.0)
    {
        return 0.0; // 裏側には、もともと届かない
    }
    if (Frame.usesRays)
    {
        return TraceShadow(worldPosition, normal);
    }
    const float4 position = mul(float4(worldPosition, 1.0), Frame.lightViewProjection); // 遠近がないので、wは1
    const float2 uv = position.xy * float2(0.5, -0.5) + 0.5; // NDCの上は、画像の上（v = 0）
    const float depth = saturate(position.z); // 範囲より奥は、いちばん奥として扱う

    // 周りの9か所で比べ、結果を平均する。奥行きのほうを平均しても、影の縁はやわらかくならない。
    const Texture2D<float> shadowMap = ResourceDescriptorHeap[Frame.shadowMap];
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            sum += shadowMap.SampleCmpLevelZero(ShadowSampler, uv, depth, int2(x, y));
        }
    }
    return sum / 9.0;
}

// 光を当てる前の、面の性質。
struct Surface
{
    float3 color;
    float3 normal; // 長さは1
    float metallic;
    float roughness;
};

// 面が返す光。鏡のように映る分は、割合だけを求める。何が映るかは、呼ぶ側が決める。
struct Light
{
    float3 color;       // 映り込みを除いた、目へ返す光
    float3 reflectance; // 映った物の色に掛ける割合
};

// directionから来る、景色の光。粗い面ほど、ぼけた景色を返す。
float3 SampleSky(float3 direction, float roughness)
{
    const TextureCube<float4> blurredSky = ResourceDescriptorHeap[Frame.blurredSky]; // 段が進むほど、粗い面に映る景色
    uint size, height, mipCount;
    blurredSky.GetDimensions(0, size, height, mipCount);
    return blurredSky.SampleLevel(LinearClamp, direction, roughness * (mipCount - 1)).rgb * Frame.environmentPower;
}

// worldPositionにある面に、光を当てる。toEyeは、目へ向かう向き。長さは1。
Light LightSurface(Surface surface, float3 worldPosition, float3 toEye)
{
    const float3 halfway = normalize(Frame.toLight + toEye); // この向きの小さな鏡だけが、光を目へ返す

    const float normalLight = saturate(dot(surface.normal, Frame.toLight));
    const float normalEye = max(dot(surface.normal, toEye), 1e-4); // 補間した法線では、縁でわずかに負になる
    const float normalHalfway = saturate(dot(surface.normal, halfway));
    const float eyeHalfway = saturate(dot(toEye, halfway));

    // 0にすると、光の点が限りなく小さく明るくなり、描画先の上限を超える。
    const float roughness = max(surface.roughness, 0.089);
    const float alpha = roughness * roughness;

    const float3 f0 = lerp(0.04, surface.color, surface.metallic); // 金属でない物は、ほぼ4%
    const float3 reflected = Fresnel(eyeHalfway, f0);
    const float3 specular = Distribution(normalHalfway, alpha) * Visibility(normalLight, normalEye, alpha) * reflected;

    // 反射した分は、中へ入らない。金属の中へ入った光は、すべて吸収される。
    const float3 albedo = surface.color * (1.0 - surface.metallic);
    const float3 diffuse = DiffuseBrdf(albedo) * (1.0 - reflected);

    // 面が光を斜めに受けるほど、同じ光が広い面積に散って、暗くなる。影は、直接届く光だけを消す。
    const float received = Frame.lightPower * normalLight * LightVisibility(worldPosition, surface.normal);
    // 周りの景色から来る光。影の計算はしていないので、物の下でも弱くならない。
    const TextureCube<float4> irradiance = ResourceDescriptorHeap[Frame.irradiance]; // その向きの面に集まる光÷π
    const Texture2D<float2> brdfTable = ResourceDescriptorHeap[Frame.brdfTable]; // 周りの光のうち、反射して目に届く割合
    const float2 share = brdfTable.SampleLevel(LinearClamp, float2(normalEye, surface.roughness), 0);

    Light light;
    light.reflectance = f0 * share.x + share.y;
    const float3 skyDiffuse = albedo * (1.0 - light.reflectance) * irradiance.SampleLevel(LinearClamp, surface.normal, 0).rgb;
    light.color = (diffuse + specular) * received + skyDiffuse * Frame.environmentPower;
    return light;
}

// 映り込みを、レイで調べる割合。粗い面ほど減らし、残りは、ぼけた景色で済ませる。
float TracedShare(float roughness)
{
    return Frame.usesReflections ? saturate((0.45 - roughness) / 0.15) : 0.0;
}
