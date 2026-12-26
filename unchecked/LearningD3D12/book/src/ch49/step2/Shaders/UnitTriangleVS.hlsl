// 裏を向いた、小さな三角形を並べる。GPUは組み立てた後で捨てるので、画素は1つも描かない。
float4 main(uint vertex : SV_VertexID) : SV_Position
{
    const uint number = vertex / 3;
    const uint corner = vertex % 3;
    const float2 place = float2(number % 1024, number / 1024 % 1024) / 512.0 - 1.0;
    // 反時計回り。カリングで捨てられる。
    const float2 offset = float2(corner == 2 ? 0.002 : 0.0, corner == 1 ? -0.002 : 0.0);
    return float4(place + offset, 0.5, 1.0);
}
