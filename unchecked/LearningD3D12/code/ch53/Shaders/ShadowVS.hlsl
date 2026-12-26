#include "Mesh.hlsli"

// 影では、奥行きだけが要る。法線やUVは読まない。
float4 main(float3 position : POSITION) : SV_Position
{
    return mul(mul(float4(position, 1.0), Objects[Draw.object].world), Frame.lightViewProjection);
}
