// 頂点シェーダーが書き、ピクセルシェーダーが読む値。
struct Varyings
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
