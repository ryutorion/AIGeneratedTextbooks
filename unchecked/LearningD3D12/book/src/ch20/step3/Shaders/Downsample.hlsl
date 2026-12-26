// 1つ大きい段を読み、半分の大きさの段を書く。
Texture2D<float4> Source : register(t0);     // SRGBのSRV。読むと、光の量になる
RWTexture2D<float4> Output : register(u0);   // UAVはSRGBにできないので、自分で変換して書く
SamplerState LinearClamp : register(s0);

struct Constants
{
    float2 texelSize; // 書く段の、1テクセル分のUV
};
ConstantBuffer<Constants> Pass : register(b0);

// 光の量を、sRGBの数値に直す。
float3 LinearToSrgb(float3 color)
{
    return select(color <= 0.0031308, color * 12.92, 1.055 * pow(color, 1.0 / 2.4) - 0.055);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    // 4つのテクセルのちょうど真ん中を読むと、線形のサンプラーが平均してくれる。
    const float2 uv = (id.xy + 0.5) * Pass.texelSize;
    const float4 color = Source.SampleLevel(LinearClamp, uv, 0);
    Output[id.xy] = float4(LinearToSrgb(color.rgb), color.a); // 範囲外への書き込みは、GPUが捨てる
}
