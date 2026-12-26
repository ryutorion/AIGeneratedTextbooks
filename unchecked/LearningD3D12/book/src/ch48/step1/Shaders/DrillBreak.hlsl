// 起きてはいけない条件を見つけたら、その場で止める。Shader Model 6.10の機能。
cbuffer Settings : register(b0)
{
    uint Limit; // これ以上の番号が来たら、おかしい
};

RWStructuredBuffer<uint> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    if (index >= Limit)
    {
        DebugBreak();
    }
    Result[index] = index;
}
