// 0から63までの節を、順につなぐ。Next[i]は、iの次の番号。最後の節には、終わりの印を書く。
static const uint End = 0xFFFFFFFF;

cbuffer Settings : register(b0)
{
    uint LastNext; // 最後の節に書く値。Endが正しい
};

RWStructuredBuffer<uint> Next : register(u0);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    Next[index] = index < 63 ? index + 1 : LastNext;
}
