// 第9章 数値と名前の対応
namespace Binlens.Core;

public static class Names
{
    public static Func<ulong, string> Of(params (ulong Value, string Name)[] table) => value =>
    {
        foreach (var (v, name) in table)
            if (v == value) return name;
        return "（未知の値）";
    };

    /// <summary>ビットごとの意味を「A | B」の形で並べる。説明できないビットは16進で残す。</summary>
    public static Func<ulong, string> Flags(params (ulong Bit, string Name)[] table) => value =>
    {
        var names = new List<string>();
        foreach (var (bit, name) in table)
        {
            if ((value & bit) != bit) continue;
            names.Add(name);
            value &= ~bit;
        }
        if (value != 0) names.Add($"0x{value:X}");
        return string.Join(" | ", names);
    };
}
