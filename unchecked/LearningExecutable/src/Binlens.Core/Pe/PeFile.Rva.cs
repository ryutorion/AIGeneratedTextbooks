// 第13章 RVAからファイルオフセットへの変換
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    /// <summary>RVAに対応するセクション。ヘッダー領域や、どこにも属さないRVAでは null。</summary>
    public PeSection? SectionOf(uint rva) => Sections?.Items.FirstOrDefault(s =>
        rva >= s.VirtualAddress && rva - s.VirtualAddress < Math.Max(s.VirtualSize, s.RawSize));

    /// <summary>変換できないときは理由を Error に入れる。</summary>
    public (long? Offset, string Error) TryMapRva(uint rva)
    {
        if (Optional is null) return (null, "ヘッダーを読めていません");
        if (SectionOf(rva) is { } s)
        {
            uint delta = rva - s.VirtualAddress;
            return delta < s.RawSize
                ? ((long)s.RawPointer + delta, "")
                : (null, $"{s.Name}の中ですが、ファイルに対応するバイトがありません（ロード時に0で埋まる）");
        }
        return rva < Optional.SizeOfHeaders
            ? (rva, "")
            : (null, "どのセクションにも属していません");
    }

    /// <summary>変換できなければ診断を残し、必ず範囲外になる -1 を返す。</summary>
    private long MapRva(uint rva, string what)
    {
        var (offset, error) = TryMapRva(rva);
        if (offset is { } at) return at;
        Diagnostics.Add(0, what, $"RVA 0x{rva:X}: {error}");
        return -1;
    }

    /// <summary>RVAで示された構造体を開く。</summary>
    private StructReader? OpenRva(uint rva, long size, string name) =>
        MapRva(rva, name) is >= 0 and var at ? StructReader.Open(_view, at, size, name) : null;

    private string? ReadStringAt(uint rva, string what) =>
        MapRva(rva, what) is >= 0 and var at ? _view.ReadCString(at, what) : null;
}
