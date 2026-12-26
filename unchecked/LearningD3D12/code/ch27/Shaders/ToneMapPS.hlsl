Texture2D<float4> Scene : register(t0);

struct ToneConstants
{
    float exposure; // 収める前に掛ける倍率
};
ConstantBuffer<ToneConstants> Tone : register(b0);

// 暗い側はほぼそのまま、明るい側ほど強く縮めて、1に近づける。映画の色作りの標準（ACES）を、簡単な式で近似したもの。
float3 ToneCurve(float3 x)
{
    return saturate(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14));
}

float4 main(float4 position : SV_Position) : SV_Target0
{
    const float3 light = Scene.Load(int3(position.xy, 0)).rgb * Tone.exposure; // 同じ位置の画素を、混ぜずに読む
    return float4(ToneCurve(light), 1.0); // sRGBへの変換は、描画先の形式が行う
}
