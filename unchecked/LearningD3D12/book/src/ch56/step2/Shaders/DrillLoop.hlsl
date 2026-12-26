// 残りがなくなるまで、少しずつ減らす。Stepが0だと、いつまでも終わらない。
cbuffer Settings : register(b0)
{
    uint Step;
};

globallycoherent RWStructuredBuffer<uint> Result : register(u0);

[numthreads(8, 8, 1)]
void main(uint index : SV_GroupIndex)
{
    uint remaining = 64;
    while (remaining > 0)
    {
        InterlockedAdd(Result[index], 1); // 書かないと、コンパイラーがループごと消すことがある
        remaining -= Step;
    }
}
