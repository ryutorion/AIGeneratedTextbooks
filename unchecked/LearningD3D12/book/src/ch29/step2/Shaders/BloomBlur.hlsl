// 1つの向きに、13画素の重み付き平均を取る。横と縦の2回で、円い形にぼける。
#include "Bloom.hlsli"

static const int Radius = 6;
static const float Weights[Radius + 1] = {0.16100, 0.14862, 0.11691, 0.07837, 0.04476, 0.02179, 0.00904}; // 標準偏差2.5のガウス分布

static const int GroupLength = 64;
groupshared float3 Line[GroupLength + 2 * Radius]; // 1本の線。同じグループの64スレッドが、一緒に使う

// 線に沿った位置から、画素の位置を求める。
int2 PixelPosition(int along, int across)
{
    return Pass.vertical ? int2(across, along) : int2(along, across);
}

float3 Load(int index, uint2 group)
{
    const int2 position = PixelPosition(group.x * GroupLength + index - Radius, group.y);
    return Source.Load(int3(clamp(position, 0, int2(Pass.size) - 1), 0)).rgb; // 外側は、端の画素で代用する
}

[numthreads(GroupLength, 1, 1)]
void main(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    // 手分けして、線を1回ずつ読む。はみ出した分は、先頭のスレッドが2つ目として読む。
    Line[thread] = Load(thread, group.xy);
    if (thread < 2 * Radius)
    {
        Line[GroupLength + thread] = Load(GroupLength + thread, group.xy);
    }
    GroupMemoryBarrierWithGroupSync(); // 全員が書き終えるまで待つ

    float3 sum = Line[thread + Radius] * Weights[0];
    for (int i = 1; i <= Radius; ++i)
    {
        sum += (Line[thread + Radius - i] + Line[thread + Radius + i]) * Weights[i];
    }
    Output[PixelPosition(group.x * GroupLength + thread, group.y)] = float4(sum, 1.0); // 範囲外は、GPUが捨てる
}
