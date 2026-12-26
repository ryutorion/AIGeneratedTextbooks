#include "Visibility.hlsli"

// 描画ごとに違う値。GPUが書いた命令の中から、1つずつ設定される。
struct DrawConstants
{
    uint object; // Objectsの何番目か
};
ConstantBuffer<DrawConstants> Draw : register(b0);
ConstantBuffer<FrameConstants> Frame : register(b1);
StructuredBuffer<ObjectConstants> Objects : register(t1); // このフレームの、すべての物

// 頂点シェーダーが書き、ピクセルシェーダーが読む値。
struct Varyings
{
    float4 position : SV_Position;
    float3 worldPosition : POSITION0;
    float3 normal : NORMAL0; // ワールド空間。補間で縮むので、使う前に長さを1に戻す
    float2 uv : TEXCOORD0;
    nointerpolation uint object : OBJECT0; // 何番目の物か。整数は補間しない
};
