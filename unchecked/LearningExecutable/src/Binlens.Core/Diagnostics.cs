// 第5章 診断：どこが、なぜ不正か
namespace Binlens.Core;

public sealed record Diagnostic(long Offset, string Where, string Why)
{
    public override string ToString() => $"[0x{Offset:X}] {Where}: {Why}";
}

public sealed class Diagnostics
{
    public const int MaxCount = 1000;
    private readonly HashSet<Diagnostic> _seen = [];
    private readonly List<Diagnostic> _items = [];

    public IReadOnlyList<Diagnostic> Items => _items;
    public ReadBudget Budget { get; } = new(); // 第49章

    /// <summary>同じ診断は1回だけ記録する。壊れ方がひどいファイルでも際限なく増やさない。</summary>
    public void Add(long offset, string where, string why)
    {
        var item = new Diagnostic(offset, where, why);
        if (_items.Count < MaxCount && _seen.Add(item)) _items.Add(item);
    }
}
