#include "Triangle.hlsli"

// 三角形が覆う画素ごとに呼ばれる。戻り値が、0番の描画先に書かれる。
float4 main(Varyings input) : SV_Target0
{
    return float4(input.color, 1.0);
}
