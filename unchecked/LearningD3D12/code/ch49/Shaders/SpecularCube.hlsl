// 粗さに応じてぼかした景色を作る。
#include "Environment.hlsli"
#include "Sampling.hlsli"

TextureCube<float4> Sky : register(t0);
SamplerState LinearClamp : register(s0);
RWTexture2DArray<float4> Output : register(u0);

static const uint SampleCount = 1024;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    // 正面から見たと仮定する。法線、目の向き、反射の中心が、すべて同じ向きになる。
    const float3 normal = CubeDirection(id);
    const float alpha = Pass.roughness * Pass.roughness;

    float3 sum = 0.0;
    float weight = 0.0;
    for (uint i = 0; i < SampleCount; ++i)
    {
        const float3 halfway = ToWorld(SampleGgx(SamplePoint(i, SampleCount), alpha), normal);
        const float3 direction = reflect(-normal, halfway);
        const float normalLight = dot(normal, direction);
        if (normalLight > 0.0)
        {
            sum += Sky.SampleLevel(LinearClamp, direction, 0).rgb * normalLight;
            weight += normalLight;
        }
    }
    Output[id] = float4(sum / weight, 1.0);
}
