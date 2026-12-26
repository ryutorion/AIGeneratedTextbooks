// 空と地面を計算で描き、キューブマップの6面に書く。
#include "Environment.hlsli"

RWTexture2DArray<float4> Output : register(u0);

// 位置から決まる、0以上1未満のでたらめな数。
float Random(float2 cell)
{
    return frac(sin(dot(cell, float2(127.1, 311.7))) * 43758.5453);
}

// 格子の角にでたらめな数を置き、間を滑らかにつなぐ。
float Noise(float2 position)
{
    const float2 cell = floor(position);
    const float2 t = smoothstep(0.0, 1.0, position - cell);
    return lerp(lerp(Random(cell), Random(cell + float2(1, 0)), t.x),
                lerp(Random(cell + float2(0, 1)), Random(cell + float2(1, 1)), t.x), t.y);
}

// directionの向きから来る光の量。
float3 Sky(float3 direction)
{
    const float3 toSun = normalize(float3(0.5, 0.8, -0.6)); // SceneRendererのtoLightと同じ
    const float3 horizon = float3(1.1, 1.4, 1.8);
    float3 color = lerp(horizon, float3(0.12, 0.35, 1.0), sqrt(saturate(direction.y)));

    // 太陽の周りの、明るくかすんだ空。太陽そのものは、直接光として別に計算している。
    color += float3(4.0, 3.2, 2.2) * pow(saturate(dot(direction, toSun)), 24.0);

    // 雲。高い所にある平らな天井に、模様を貼る。
    const float2 ceiling = direction.xz / max(direction.y + 0.15, 0.05) * 1.5;
    const float cloud = Noise(ceiling) * 0.55 + Noise(ceiling * 2.1) * 0.3 + Noise(ceiling * 4.3) * 0.15;
    color = lerp(color, float3(2.6, 2.6, 2.7), smoothstep(0.5, 0.75, cloud) * smoothstep(0.02, 0.25, direction.y));

    // 日なたの地面が返す光。
    const float3 ground = float3(1.5, 1.45, 1.4);
    return lerp(ground, color, smoothstep(-0.02, 0.02, direction.y));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    Output[id] = float4(Sky(CubeDirection(id)), 1.0);
}
