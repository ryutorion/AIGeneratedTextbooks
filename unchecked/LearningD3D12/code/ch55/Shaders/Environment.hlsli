// 環境光を準備するシェーダーで、共通に使うもの。

struct EnvironmentConstants
{
    uint size;       // 書く段の、縦と横のテクセル数
    float roughness; // 0なら鏡、1ならざらざら
};
ConstantBuffer<EnvironmentConstants> Pass : register(b0);

// キューブマップのテクセルが、中心から見てどの向きにあるか。faceの順番は、+X、-X、+Y、-Y、+Z、-Z。
float3 CubeDirection(uint3 id)
{
    const float2 p = (id.xy + 0.5) / Pass.size * 2.0 - 1.0; // 面の中央が0。yは下が正
    const float3 directions[6] = {
        float3(1.0, -p.y, -p.x), float3(-1.0, -p.y, p.x), float3(p.x, 1.0, p.y),
        float3(p.x, -1.0, -p.y), float3(p.x, -p.y, 1.0),  float3(-p.x, -p.y, -1.0),
    };
    return normalize(directions[id.z]);
}
