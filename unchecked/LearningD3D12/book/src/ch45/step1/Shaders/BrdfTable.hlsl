// どの向きからも明るさ1の光が来るとき、目に届く割合の表。横が法線と目の内積、縦が粗さ。
// 目に届く光 = f0 × 赤 + 緑
#include "Environment.hlsli"
#include "Sampling.hlsli"

RWTexture2DArray<float2> Output : register(u0);

static const uint SampleCount = 1024;

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const float2 uv = (id.xy + 0.5) / Pass.size;
    const float normalEye = uv.x;
    const float alpha = uv.y * uv.y;
    const float3 toEye = float3(sqrt(1.0 - normalEye * normalEye), 0.0, normalEye); // 法線は+z

    float2 sum = 0.0;
    for (uint i = 0; i < SampleCount; ++i)
    {
        const float3 halfway = SampleGgx(SamplePoint(i, SampleCount), alpha);
        const float eyeHalfway = dot(toEye, halfway);
        const float3 toLight = 2.0 * eyeHalfway * halfway - toEye;
        if (toLight.z > 0.0 && eyeHalfway > 0.0)
        {
            // D×V×cosθを、この向きを選ぶ割合で割ったもの。Dは約分されて消える。
            const float share = Visibility(toLight.z, normalEye, alpha) * toLight.z * 4.0 * eyeHalfway / halfway.z;
            const float fresnel = pow(1.0 - eyeHalfway, 5.0);
            sum += share * float2(1.0 - fresnel, fresnel); // f0に掛ける分と、掛けない分
        }
    }
    Output[id] = sum / SampleCount;
}
