struct FullscreenVertex
{
    float4 position : SV_Position;
    float2 screen : POSITION0; // 左が-1、右が1、下が-1、上が1
};

// 画面全体を覆う、大きな三角形1つ。はみ出した部分は、GPUが切り落とす。
FullscreenVertex main(uint vertex : SV_VertexID)
{
    // 0番が左上(-1, 1)、1番が右の外(3, 1)、2番が下の外(-1, -3)。時計回り。
    FullscreenVertex output;
    output.screen = float2(vertex == 1 ? 3.0 : -1.0, vertex == 2 ? -3.0 : 1.0);
    output.position = float4(output.screen, 0.0, 1.0); // 奥行き0は、いちばん奥（Reversed-Z）
    return output;
}
