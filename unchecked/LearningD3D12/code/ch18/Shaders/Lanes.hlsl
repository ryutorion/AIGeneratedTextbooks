struct LaneInfo
{
    uint lane;        // ウェーブの中での番号
    uint laneCount;   // ウェーブの幅
    uint firstThread; // 同じウェーブの、最初のスレッドの番号
};

RWStructuredBuffer<LaneInfo> Output : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    LaneInfo info;
    info.lane = WaveGetLaneIndex();
    info.laneCount = WaveGetLaneCount();
    info.firstThread = WaveReadLaneFirst(id.x);
    Output[id.x] = info;
}
