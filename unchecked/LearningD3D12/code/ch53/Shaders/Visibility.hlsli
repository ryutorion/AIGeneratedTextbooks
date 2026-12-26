#include "Scene.hlsli"

// 増幅シェーダーの1つのグループが、調べるメッシュレットの数。
static const uint MeshletsPerGroup = 32;

// モデルの座標の球を、ワールド空間へ写す。
float4 WorldSphere(float3 center, float radius, float4x4 world)
{
    // 縦横で違う倍率なら、いちばん大きい物に合わせる。
    const float scale = max(length(world[0].xyz), max(length(world[1].xyz), length(world[2].xyz)));
    return float4(mul(float4(center, 1.0), world).xyz, radius * scale);
}

// 球が、写る範囲に少しでも入っているか。Visibility.hのIsSphereVisibleと同じ計算。
bool IsInView(float4 sphere, float4x4 viewProjection)
{
    const float4x4 columns = transpose(viewProjection);
    const float4 planes[5] = {
        columns[3] + columns[0], columns[3] - columns[0], columns[3] + columns[1],
        columns[3] - columns[1], columns[3] - columns[2],
    };
    for (int i = 0; i < 5; ++i)
    {
        if (dot(planes[i], float4(sphere.xyz, 1.0)) < -sphere.w * length(planes[i].xyz))
        {
            return false;
        }
    }
    return true;
}
