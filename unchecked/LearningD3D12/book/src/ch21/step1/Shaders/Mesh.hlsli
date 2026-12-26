// 描くたびに変わる小さな値。アプリのObjectConstantsと、同じ順に並べる。
struct ObjectConstants
{
    float4x4 world;
    float uvScale; // 1つの面に、画像を何回並べるか
};
ConstantBuffer<ObjectConstants> Object : register(b0);

// フレームの間は変わらない値。アプリのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    float4x4 viewProjection;
};
ConstantBuffer<FrameConstants> Frame : register(b1);

// 頂点シェーダーが書き、ピクセルシェーダーが読む値。
struct Varyings
{
    float4 position : SV_Position;
    float3 worldPosition : POSITION0;
    float3 normal : NORMAL0; // ワールド空間。補間で縮むので、使う前に長さを1に戻す
    float2 uv : TEXCOORD0;
};
