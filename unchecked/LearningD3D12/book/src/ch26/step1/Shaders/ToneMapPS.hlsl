Texture2D<float4> Scene : register(t0);

struct ToneConstants
{
    float exposure; // 収める前に掛ける倍率
};
ConstantBuffer<ToneConstants> Tone : register(b0);

float4 main(float4 position : SV_Position) : SV_Target0
{
    const float3 light = Scene.Load(int3(position.xy, 0)).rgb * Tone.exposure; // 同じ位置の画素を、混ぜずに読む
    return float4(saturate(light), 1.0); // sRGBへの変換は、描画先の形式が行う
}
