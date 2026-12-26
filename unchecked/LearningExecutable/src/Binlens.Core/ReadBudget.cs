// 第49章 1つのファイルに費やす読み取り量の上限
namespace Binlens.Core;

/// <summary>同じ場所を何度も読ませる細工で、処理が終わらなくなるのを防ぐ。</summary>
public sealed class ReadBudget
{
    public const string Message = "読み取り量の上限を超えたため、解析を打ち切りました";
    private long _remaining = 1L << 26;

    /// <summary>
    /// 1回の読み取りを「長さ＋16」と数え、短い読み取りの繰り返しも無料にしない。
    /// 大きなかたまりを1回で切り出す操作は軽いので、長さは4096で頭打ちにする。
    /// </summary>
    public bool Spend(long length)
    {
        if (_remaining <= 0) return false;
        _remaining -= Math.Min(length, 4096) + 16;
        return true;
    }
}
