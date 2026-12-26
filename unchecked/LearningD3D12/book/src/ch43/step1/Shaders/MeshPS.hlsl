#include "Lighting.hlsli"

float4 main(Varyings input) : SV_Target0
{
    const ObjectConstants object = Objects[input.object];
    Surface surface;
    surface.color = Color.Sample(Sampler, input.uv).rgb * object.color.rgb;
    surface.normal = normalize(input.normal);
    surface.metallic = object.metallic;
    surface.roughness = object.roughness;
    return float4(min(Shade(surface, input.worldPosition), 65000.0), 1.0); // 描画先に書ける最大は、65,504
}
