// ブルームのシェーダーで、共通に使うもの。

struct BloomConstants
{
    uint2 size;    // 書くテクスチャの大きさ
    uint vertical; // 1なら縦、0なら横にぼかす
};
ConstantBuffer<BloomConstants> Pass : register(b0);

Texture2D<float4> Source : register(t0);
RWTexture2D<float4> Output : register(u0);
SamplerState LinearClamp : register(s0);
