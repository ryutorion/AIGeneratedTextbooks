// 画面全体を覆う、大きな三角形1つ。はみ出した部分は、GPUが切り落とす。
float4 main(uint vertex : SV_VertexID) : SV_Position
{
    // 0番が左上(-1, 1)、1番が右の外(3, 1)、2番が下の外(-1, -3)。時計回り。
    const float2 corner = float2(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? -3.0 : 1.0);
    return float4(corner, 0.0, 1.0);
}
