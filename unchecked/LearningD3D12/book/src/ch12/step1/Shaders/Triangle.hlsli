// 頂点シェーダーが書き、ピクセルシェーダーが読む値。
struct Varyings
{
    float4 position : SV_Position; // 画面のどこか。GPUが特別に扱う
    float3 color : COLOR;          // 3つの頂点の間で、なめらかに混ぜられる
};
