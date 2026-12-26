// わざと終わらないシェーダー。TDRを起こすときだけ実行される。
// 先頭の値は誰も書き換えないので、ループを抜ける条件は成立しない。
// globallycoherentで毎回読み直させ、ループが最適化で消えないようにする。
globallycoherent RWByteAddressBuffer gState : register(u0);

[RootSignature("UAV(u0)")]
[numthreads(8, 8, 1)]
void main()
{
    while (gState.Load(0) == 0)
    {
        gState.InterlockedAdd(4, 1);
    }
}
