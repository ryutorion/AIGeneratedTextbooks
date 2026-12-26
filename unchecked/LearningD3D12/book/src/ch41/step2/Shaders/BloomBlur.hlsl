// 1つの向きに、13画素の重み付き平均を取る。横と縦の2回で、円い形にぼける。
#include "Bloom.hlsli"

static const int Radius = 6;
static const float Weights[Radius + 1] = {0.16100, 0.14862, 0.11691, 0.07837, 0.04476, 0.02179, 0.00904}; // 標準偏差2.5のガウス分布

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const int2 step = Pass.vertical ? int2(0, 1) : int2(1, 0);
    float3 sum = 0.0;
    for (int i = -Radius; i <= Radius; ++i)
    {
        const int2 position = clamp(int2(id.xy) + step * i, 0, int2(Pass.size) - 1); // 外側は、端の画素で代用する
        sum += Source.Load(int3(position, 0)).rgb * Weights[abs(i)];
    }

    // 粗い段は、もう十分にぼけているので、1回読んで混ぜるだけでよい。
    const float3 coarse = Coarse.SampleLevel(LinearClamp, (id.xy + 0.5) / Pass.size, 0).rgb;
    Output[id.xy] = float4(lerp(sum, coarse, Pass.coarseAmount), 1.0);
}
