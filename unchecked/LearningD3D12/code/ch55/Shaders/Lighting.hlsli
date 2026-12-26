// ピクセルシェーダーで光を当てる。
#include "Shading.hlsli"

SamplerState Sampler : register(s0);

// 物に貼る画像の色。
float3 SampleColor(ObjectConstants object, float2 uv)
{
    // 1回の描画に、違う画像の物が混ざる。隣の画素と番号が違ってもよい、とコンパイラーに伝える。
    const Texture2D<float4> texture = ResourceDescriptorHeap[NonUniformResourceIndex(object.texture)];
    return texture.Sample(Sampler, uv).rgb * object.color.rgb;
}

// 描画先に書く値。
struct Pixel
{
    float4 color : SV_Target0;
    float4 surface : SV_Target1;     // rgbは法線、aは粗さ
    float4 reflectance : SV_Target2; // 映った物の色に掛ける割合。0なら、映り込みを調べない
};

// 映り込みは、まわりの景色だけにして、目へ返す光を求める。
float3 Shade(Surface surface, float3 worldPosition)
{
    const float3 toEye = normalize(Frame.cameraPosition - worldPosition);
    const Light light = LightSurface(surface, worldPosition, toEye);
    return light.color + light.reflectance * SampleSky(reflect(-toEye, surface.normal), surface.roughness);
}
