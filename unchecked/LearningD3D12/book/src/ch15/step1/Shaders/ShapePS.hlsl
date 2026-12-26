#include "Shape.hlsli"

float4 main(Varyings input) : SV_Target0
{
    return float4(input.color, 1.0);
}
