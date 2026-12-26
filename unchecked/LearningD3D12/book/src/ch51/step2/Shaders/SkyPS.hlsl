TextureCube<float4> Sky : register(t0);
SamplerState LinearClamp : register(s0);

struct SkyConstants
{
    float4 right;   // 画面の中央から右端まで
    float4 up;      // 画面の中央から上端まで
    float4 forward; // 画面の中央の向き
    float4 toSun;   // 太陽の向き
};
ConstantBuffer<SkyConstants> View : register(b0);

float4 main(float4 position : SV_Position, float2 screen : POSITION0) : SV_Target0
{
    const float3 direction = View.forward.xyz + View.right.xyz * screen.x + View.up.xyz * screen.y;
    const float3 sky = Sky.Sample(LinearClamp, direction).rgb; // 長さは1でなくてよい

    // 半径1度の円。本物より大きく、ずっと暗いが、空の千倍は明るい。
    const float sun = smoothstep(cos(radians(1.1)), cos(radians(1.0)), dot(normalize(direction), View.toSun.xyz));
    return float4(sky + sun * float3(3000.0, 2700.0, 2200.0), 1.0);
}
