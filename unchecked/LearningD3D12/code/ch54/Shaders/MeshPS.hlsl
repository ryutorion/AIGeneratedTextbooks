#include "Lighting.hlsli"

Pixel main(Varyings input)
{
    const ObjectConstants object = Objects[input.object];
    Surface surface;
    surface.color = SampleColor(object, input.uv);
    surface.normal = normalize(input.normal);
    surface.metallic = object.metallic;
    surface.roughness = object.roughness;

    const float3 toEye = normalize(Frame.cameraPosition - input.worldPosition);
    const Light light = LightSurface(surface, input.worldPosition, toEye);
    const float3 sky = SampleSky(reflect(-toEye, surface.normal), surface.roughness);
    const float3 color = light.color + light.reflectance * sky * (1.0 - TracedShare(surface.roughness));

    Pixel pixel;
    pixel.color = float4(min(color, 65000.0), 1.0); // 描画先に書ける最大は、65,504
    pixel.surface = float4(surface.normal, surface.roughness);
    pixel.reflectance = float4(light.reflectance, 0.0);
    return pixel;
}
