// 物ごとに違う値。アプリのObjectConstantsと、同じ順に並べる。
struct ObjectConstants
{
    float4x4 world;
    float4 color;    // 画像の色に掛ける
    float uvScale;   // 1つの面に、画像を何回並べるか
    float specular;  // 鏡のような反射の強さ
    float shininess; // 大きいほど、反射が小さく鋭い
};
StructuredBuffer<ObjectConstants> Objects : register(t1); // 1回の描画で描く物の数だけ並ぶ

// フレームの間は変わらない値。アプリのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    float4x4 viewProjection;
    float4x4 lightViewProjection; // 光の側から見る変換
    float3 cameraPosition;
    float ambient;     // 影の側にも届く、周りからの光の強さ
    float3 toLight;    // 光が来る向き。長さは1
    float lightPower;  // 光の強さ
};
ConstantBuffer<FrameConstants> Frame : register(b1);

// 頂点シェーダーが書き、ピクセルシェーダーが読む値。
struct Varyings
{
    float4 position : SV_Position;
    float3 worldPosition : POSITION0;
    float3 normal : NORMAL0; // ワールド空間。補間で縮むので、使う前に長さを1に戻す
    float2 uv : TEXCOORD0;
    nointerpolation uint object : OBJECT0; // 何番目の物か。整数は補間しない
};
