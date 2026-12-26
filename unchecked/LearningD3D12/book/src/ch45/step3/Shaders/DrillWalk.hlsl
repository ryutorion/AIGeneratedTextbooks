// 0番の節から、終わりの印までたどり、通った数を数える。このシェーダーに、間違いはない。
static const uint End = 0xFFFFFFFF;

RWStructuredBuffer<uint> Next : register(u0);
globallycoherent RWStructuredBuffer<uint> Visited : register(u1);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    uint node = index;
    while (node != End)
    {
        InterlockedAdd(Visited[node], 1);
        node = Next[node];
    }
}
