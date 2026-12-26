// GPUを忙しくするための、意味のない計算。回数は決まっているので、必ず短い時間で終わる。
RWStructuredBuffer<float> Result : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    float value = id.x * 0.001;
    for (int i = 0; i < 2048; ++i)
    {
        value = sin(value) + cos(value * 1.7);
    }
    Result[id.x % 64] = value; // 必ず書く。使わない結果は、コンパイラーが計算ごと消してしまう
}
