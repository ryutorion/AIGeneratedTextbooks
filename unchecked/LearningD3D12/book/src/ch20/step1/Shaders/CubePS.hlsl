#include "Cube.hlsli"

Texture2D<float4> Color : register(t0);
SamplerState Sampler : register(s0);

float4 main(Varyings input) : SV_Target0
{
    return Color.Sample(Sampler, input.uv);
}
