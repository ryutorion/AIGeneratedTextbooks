// 物ごとに違う値。アプリのObjectConstantsと、同じ順に並べる。
struct ObjectConstants
{
    float4x4 world;
    float4 color;    // 画像の色に掛ける
    float uvScale;   // 1つの面に、画像を何回並べるか
    float metallic;  // 1なら金属、0ならそれ以外
    float roughness; // 0なら鏡、1ならざらざら
    uint texture;    // 画像の番号
    uint mesh;       // 形の番号
};
StructuredBuffer<ObjectConstants> Objects : register(t1); // 1回の描画で描く物の数だけ並ぶ

// フレームの間は変わらない値。アプリのFrameConstantsと、同じ順に並べる。
struct FrameConstants
{
    float4x4 viewProjection;
    float4x4 lightViewProjection; // 光の側から見る変換
    float3 cameraPosition;
    float environmentPower; // 周りの景色から来る光に掛ける倍率
    float3 toLight;    // 光が来る向き。長さは1
    float lightPower;  // 光に正面を向けた面が、受ける光の量
    uint shadowMap;    // ここから下は、ResourceDescriptorHeapの番号
    uint irradiance;
    uint blurredSky;
    uint brdfTable;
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
