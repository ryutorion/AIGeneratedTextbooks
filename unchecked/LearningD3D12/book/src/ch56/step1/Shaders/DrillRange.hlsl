// 正しいディスクリプタを使い、要素の番号だけを範囲外にする。読むだけで、書かない。
cbuffer Settings : register(b0)
{
    uint FirstElement;
};

StructuredBuffer<uint> Sources[] : register(t0, space1);
RWStructuredBuffer<uint> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    Result[index] = Sources[0][FirstElement + index] + 1; // 読めた値が0なら、1になる
}
