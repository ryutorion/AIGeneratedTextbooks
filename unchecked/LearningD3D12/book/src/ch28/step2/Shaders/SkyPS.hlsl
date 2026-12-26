TextureCube<float4> Sky : register(t0);
SamplerState LinearClamp : register(s0);

struct SkyConstants
{
    float4 right;   // 画面の中央から右端まで
    float4 up;      // 画面の中央から上端まで
    float4 forward; // 画面の中央の向き
};
ConstantBuffer<SkyConstants> View : register(b0);

float4 main(float4 position : SV_Position, float2 screen : POSITION0) : SV_Target0
{
    const float3 direction = View.forward.xyz + View.right.xyz * screen.x + View.up.xyz * screen.y;
    return float4(Sky.Sample(LinearClamp, direction).rgb, 1.0); // 長さは1でなくてよい
}
