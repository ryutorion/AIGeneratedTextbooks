// ブルームのシェーダーで、共通に使うもの。

struct BloomConstants
{
    uint2 size;    // 書くテクスチャの大きさ
    uint vertical; // 1なら縦、0なら横にぼかす
    float coarseAmount; // 粗い段を混ぜる割合
};
ConstantBuffer<BloomConstants> Pass : register(b0);

Texture2D<float4> Source : register(t0);
Texture2D<float4> Coarse : register(t1); // 1つ粗い段の、ぼかし終えた画像
RWTexture2D<float4> Output : register(u0);
SamplerState LinearClamp : register(s0);
