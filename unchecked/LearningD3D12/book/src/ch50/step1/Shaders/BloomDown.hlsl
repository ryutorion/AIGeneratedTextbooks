// 半分の大きさに縮める。
#include "Bloom.hlsli"

// 明るい画素ほど軽くする。1画素だけの強い光が、ちらつくのを防ぐ。
float Weight(float3 color)
{
    return 1.0 / (1.0 + max(color.r, max(color.g, color.b)));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    // 1つの点が元の4画素の平均になる。それを、少し離れた4つの点で読む。
    const float2 texel = 1.0 / Pass.size;
    const float2 uv = (id.xy + 0.5) * texel;
    float3 sum = 0.0;
    float total = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        const float2 offset = float2(i & 1, i >> 1) - 0.5;
        const float3 color = Source.SampleLevel(LinearClamp, uv + offset * texel, 0).rgb;
        sum += color * Weight(color);
        total += Weight(color);
    }
    Output[id.xy] = float4(sum / total, 1.0);
}
