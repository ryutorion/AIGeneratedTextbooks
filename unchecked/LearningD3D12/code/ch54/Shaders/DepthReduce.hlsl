// 深度を、縮めた段に写す。1画素には、覆う範囲の、いちばん遠い値（Reversed-Zでは最小）を残す。
struct ReduceConstants
{
    uint2 sourceSize;
    uint2 outputSize;
    uint source;  // 読む画像の番号
    uint output;  // 書く段の番号
    uint isDepth; // 1なら深度バッファー、0なら1つ細かい段から読む
};
ConstantBuffer<ReduceConstants> Pass : register(b0);

float Load(uint2 position)
{
    if (Pass.isDepth)
    {
        const Texture2D<float> depth = ResourceDescriptorHeap[Pass.source];
        return depth[position];
    }
    const RWTexture2D<float> level = ResourceDescriptorHeap[Pass.source];
    return level[position];
}

[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID)
{
    if (any(id >= Pass.outputSize))
    {
        return;
    }
    // 割り切れないときは、少しでも重なる画素を、すべて含める。
    const uint2 first = id * Pass.sourceSize / Pass.outputSize;
    const uint2 last = ((id + 1) * Pass.sourceSize + Pass.outputSize - 1) / Pass.outputSize;
    float farthest = 1.0;
    for (uint y = first.y; y < last.y; ++y)
    {
        for (uint x = first.x; x < last.x; ++x)
        {
            farthest = min(farthest, Load(uint2(x, y)));
        }
    }
    RWTexture2D<float> output = ResourceDescriptorHeap[Pass.output];
    output[id] = farthest;
}
