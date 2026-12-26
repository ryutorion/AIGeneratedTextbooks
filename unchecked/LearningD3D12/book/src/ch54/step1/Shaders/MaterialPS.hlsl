#include "Lighting.hlsli"

// ビルドのときに、FEATURESを0から31まで変えて、32個のシェーダーを作る。
#ifndef FEATURES
#error FEATURESが決まっていません
#endif
#define HAS(feature) ((FEATURES & (feature)) != 0)
#define STRIPES 1
#define BUMPS 2
#define FLAKES 4
#define COAT 8
#define RIM 16

// 位置から決まる、0以上1未満の値。
float Hash(float3 p)
{
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.x + p.y) * p.z);
}

// 格子の点の値を、なめらかにつないだ模様。
float Noise(float3 p)
{
    const float3 cell = floor(p);
    float3 t = p - cell;
    t = t * t * (3.0 - 2.0 * t);
    float sum = 0.0;
    for (int i = 0; i < 8; ++i)
    {
        const float3 corner = float3(i & 1, (i >> 1) & 1, i >> 2);
        const float3 weight = lerp(1.0 - t, t, corner);
        sum += Hash(cell + corner) * weight.x * weight.y * weight.z;
    }
    return sum;
}

Pixel main(Varyings input)
{
    const ObjectConstants object = Objects[input.object];
    const float3 sphere = normalize(input.normal); // 球なので、模様の座標にも使える
    Surface surface;
    surface.color = SampleColor(object, input.uv);
    surface.normal = sphere;
    surface.metallic = object.metallic;
    surface.roughness = object.roughness;

    if (HAS(STRIPES))
    {
        surface.color = lerp(surface.color, 0.8, step(0.5, frac(sphere.y * 4.0)));
    }
    if (HAS(BUMPS))
    {
        const float3 p = sphere * 12.0;
        const float e = 0.05;
        const float center = Noise(p);
        const float3 slope = float3(Noise(p + float3(e, 0, 0)), Noise(p + float3(0, e, 0)), Noise(p + float3(0, 0, e))) - center;
        surface.normal = normalize(sphere - slope * 4.0);
    }
    if (HAS(FLAKES))
    {
        const float flake = step(0.7, Hash(floor(sphere * 40.0)));
        surface.metallic = lerp(surface.metallic, 1.0, flake);
        surface.roughness = lerp(surface.roughness, 0.25, flake);
    }

    float3 light = Shade(surface, input.worldPosition);
    if (HAS(COAT))
    {
        // 表面に、薄く透明な層を重ねる。
        Surface coat;
        coat.color = 0.0;
        coat.normal = sphere;
        coat.metallic = 0.0;
        coat.roughness = 0.1;
        light = light * 0.96 + Shade(coat, input.worldPosition);
    }
    if (HAS(RIM))
    {
        const float3 toEye = normalize(Frame.cameraPosition - input.worldPosition);
        light += surface.color * pow(1.0 - saturate(dot(sphere, toEye)), 3.0) * 4.0;
    }

    Pixel pixel;
    pixel.color = float4(min(light, 65000.0), 1.0);
    pixel.surface = 0.0;
    pixel.reflectance = 0.0; // 見本では、景色だけを映す
    return pixel;
}
