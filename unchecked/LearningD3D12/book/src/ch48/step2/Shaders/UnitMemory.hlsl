// 決まった回数だけ、ばらばらの番地を読む。範囲を変えると、どのメモリから届くかが変わる。
struct Constants
{
    uint mask; // 読む範囲のバイト数から1を引いた値。範囲は2の累乗
};
ConstantBuffer<Constants> Range : register(b0);
ByteAddressBuffer Source : register(t0);
RWStructuredBuffer<uint> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint seed = id.x * 747796405u + 1u;
    uint4 sum = 0;
    for (int i = 0; i < 64; ++i)
    {
        seed = seed * 1664525u + 1013904223u; // 簡単な乱数
        sum += Source.Load4((seed >> 3) & Range.mask & ~15u); // 16バイトを読む
    }
    Result[id.x % 64] = sum.x ^ sum.y ^ sum.z ^ sum.w; // 必ず書く
}
