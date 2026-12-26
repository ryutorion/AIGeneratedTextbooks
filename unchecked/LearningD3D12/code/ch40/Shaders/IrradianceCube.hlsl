// 面に集まる光を、法線の向きごとに合計する。
#include "Environment.hlsli"
#include "Sampling.hlsli"

TextureCube<float4> Sky : register(t0);
SamplerState LinearClamp : register(s0);
RWTexture2DArray<float4> Output : register(u0);

static const uint SampleCount = 4096;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const float3 normal = CubeDirection(id);
    float3 sum = 0.0;
    for (uint i = 0; i < SampleCount; ++i)
    {
        const float3 direction = ToWorld(SampleCosine(SamplePoint(i, SampleCount)), normal);
        sum += Sky.SampleLevel(LinearClamp, direction, 0).rgb;
    }
    // cosθ÷πの割合で選んだので、平均がそのまま「集まった光÷π」になる。
    Output[id] = float4(sum / SampleCount, 1.0);
}
