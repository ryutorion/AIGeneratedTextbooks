// 描画と、間引きの両方で使う型。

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

// 1つの形が、大きなバッファーのどこにあるか。アプリのMeshInfoと、同じ順に並べる。
struct MeshInfo
{
    uint indexCount;
    uint firstIndex;
    int baseVertex;
    float3 center; // 形を囲む球。モデルの座標
    float radius;
    uint firstMeshlet;
    uint meshletCount;
};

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
    uint rayScene;
    uint usesRays; // 1なら、影をレイで調べる
    uint usesReflections; // 1なら、なめらかな面の映り込みを、Reflections.hlslが加える
};
