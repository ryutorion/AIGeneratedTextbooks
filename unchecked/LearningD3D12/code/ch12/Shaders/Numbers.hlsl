// 書き込み先のバッファー。u0という番号で、アプリ側と結び付ける。
RWStructuredBuffer<uint> Output : register(u0);

// 64個を1組として、mainを1個ずつ別のidで動かす。
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    Output[id.x] = id.x * 2 + 1;
}
