// 渡された番地から、飛び飛びに読んで足す。番地が正しいかどうかは、調べられない。
StructuredBuffer<uint> Source : register(t0);
RWStructuredBuffer<uint> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    uint sum = 0;
    for (uint i = 0; i < 64; ++i)
    {
        sum += Source[(index * 64 + i) * 1024]; // 4KBおきに、16MBの全体
    }
    Result[index] = sum;
}
