// 向きを、偏りなく、または大事な向きに集めて選ぶ。
#include "Brdf.hlsli"

// count個のうちindex番目の点。0以上1未満の四角の中に、まんべんなく散らばる（Hammersley点列）。
float2 SamplePoint(uint index, uint count)
{
    return float2((index + 0.5) / count, reversebits(index) * 2.3283064365386963e-10); // 2の32乗で割る
}

// zがnormalを向くように、向きを回す。
float3 ToWorld(float3 direction, float3 normal)
{
    const float3 helper = abs(normal.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0); // normalと平行でない向き
    const float3 tangent = normalize(cross(helper, normal));
    return tangent * direction.x + cross(normal, tangent) * direction.y + normal * direction.z;
}

// 法線に近い向きほど、多く選ぶ。選ぶ割合は、cosθ÷π。
float3 SampleCosine(float2 random)
{
    const float radius = sqrt(random.x);
    const float angle = 2.0 * Pi * random.y;
    return float3(radius * cos(angle), radius * sin(angle), sqrt(1.0 - random.x));
}

// 小さな鏡の向き。GGXの分布のとおりに選ぶので、滑らかな面では、法線の近くに集まる。
float3 SampleGgx(float2 random, float alpha)
{
    const float z = sqrt((1.0 - random.x) / (1.0 + (alpha * alpha - 1.0) * random.x));
    const float radius = sqrt(saturate(1.0 - z * z)); // 誤差でzが1を超えると、負の数の平方根になる
    const float angle = 2.0 * Pi * random.y;
    return float3(radius * cos(angle), radius * sin(angle), z);
}
