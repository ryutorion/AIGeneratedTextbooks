// 番号でディスクリプタを選び、その先のバッファーを読む。
cbuffer Settings : register(b0)
{
    uint DescriptorIndex; // 何番のディスクリプタを使うか
};

StructuredBuffer<uint> Sources[] : register(t0, space1);
RWStructuredBuffer<uint> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    Result[index] = Sources[DescriptorIndex][index];
}
