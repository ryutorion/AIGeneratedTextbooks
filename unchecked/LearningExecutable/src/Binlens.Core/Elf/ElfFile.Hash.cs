// 第32章 ハッシュ表と、動的シンボルの個数
using System.Text;

namespace Binlens.Core.Elf;

/// <summary>SymbolCount が null なのは、表はあるが個数を決められないとき。</summary>
public sealed record ElfHashTable(Node Node, ulong? SymbolCount);

public sealed partial class ElfFile
{
    public static uint SysVHash(string name)
    {
        uint h = 0;
        foreach (byte c in Encoding.UTF8.GetBytes(name))
        {
            h = (h << 4) + c;
            uint high = h & 0xF0000000;
            if (high != 0) h ^= high >> 24;
            h &= ~high;
        }
        return h;
    }

    public static uint GnuHash(string name)
    {
        uint h = 5381;
        foreach (byte c in Encoding.UTF8.GetBytes(name)) h = h * 33 + c;
        return h;
    }

    public ElfHashTable? Hash => field ??= ReadHash();

    private ElfHashTable? ReadHash()
    {
        if (Dynamic is not { } d) return null;
        var root = new Node("ハッシュ表", 0, 0);
        ulong? fromSysV = d[DtHash] is { } sysv ? ReadSysVHash(sysv, root) : null;
        ulong? fromGnu = d[DtGnuHash] is { } gnu ? ReadGnuHash(gnu, root) : null;
        if (fromSysV is { } a && fromGnu is { } b && a != b)
            Diagnostics.Add(root.Offset, "ハッシュ表", $"シンボルの個数が食い違っています（SysV {a}、GNU {b}）");
        if (root.Children.Count == 0) return null;
        ulong? count = fromSysV ?? fromGnu;
        root.Value = count is null ? "シンボルの個数は決められない" : $"動的シンボルは{count}個";
        return new ElfHashTable(root, count);
    }

    private ulong? ReadSysVHash(ulong address, Node root)
    {
        if (MapAddress(address, "DT_HASH") is not (>= 0 and var at)) return null;
        if (_view.ReadUInt(at, 4, "nbucket") is not { } buckets || _view.ReadUInt(at + 4, 4, "nchain") is not { } chains)
            return null;
        if (StructReader.Open(_view, at, 8 + (long)(buckets + chains) * 4, "SysV形式") is not { } r) return null;
        r.U32("nbucket");
        r.U32("nchain", _ => "（シンボルの個数と同じ）");
        for (ulong i = 0; i < buckets; i++) r.U32($"bucket[{i}]");
        for (ulong i = 0; i < chains; i++) r.U32($"chain[{i}]");
        root.Add(r.Node);
        return chains;
    }

    private ulong? ReadGnuHash(ulong address, Node root)
    {
        if (MapAddress(address, "DT_GNU_HASH") is not (>= 0 and var at)) return null;
        int word = Header!.Is64 ? 8 : 4;
        if (_view.ReadUInt(at, 4, "nbuckets") is not { } buckets
            || _view.ReadUInt(at + 8, 4, "bloom_size") is not { } bloom) return null;
        long size = 16 + (long)bloom * word + (long)buckets * 4;
        if (StructReader.Open(_view, at, size, "GNU形式") is not { } r) return null;
        r.U32("nbuckets");
        uint first = r.U32("symoffset", _ => "（ここより前のシンボルは表にない）");
        r.U32("bloom_size");
        r.U32("bloom_shift");
        for (ulong i = 0; i < bloom; i++) r.Native($"bloom[{i}]", word == 8);
        uint last = 0;
        for (ulong i = 0; i < buckets; i++) last = Math.Max(last, r.U32($"bucket[{i}]"));
        root.Add(r.Node);
        if (last < first) return null; // 登録されたシンボルが1つもなく、個数の手がかりがない
        // いちばん後ろの鎖を、最下位ビットが1の要素（鎖の終わり）までたどる。
        for (uint i = last; ; i++)
        {
            if (_view.ReadUInt(at + size + (i - first) * 4L, 4, "GNUハッシュの鎖") is not { } value) return null;
            if ((value & 1) != 0) return i + 1UL;
        }
    }

    /// <summary>
    /// 動的シンボル。個数はハッシュ表、セクション、表の並びの順に手がかりを探す。
    /// 最後の方法は「シンボル表の直後に文字列表がある」という慣習による推定で、仕様の保証はない。
    /// </summary>
    public IReadOnlyList<ElfSymbol> DynamicSymbols => field ??= ReadDynamicSymbols();

    private List<ElfSymbol> ReadDynamicSymbols()
    {
        if (Dynamic is not { } d || d[DtSymTab] is not { } symbols || d[DtStrTab] is not { } strings) return [];
        ulong? count = Hash?.SymbolCount;
        if (count is null && Sections?.Items.FirstOrDefault(s => s.Type == ShtDynsym) is { } section)
            count = section.Size / (Header!.Is64 ? 24u : 16u);
        if (count is null && strings > symbols) count = (strings - symbols) / (Header!.Is64 ? 24u : 16u);
        long at = MapAddress(symbols, "DT_SYMTAB"), text = MapAddress(strings, "DT_STRTAB");
        if (count is null || at < 0 || text < 0) return [];
        return ReadSymbols("動的シンボル", at, count.Value, text, d[DtStrSz] ?? 0, out _) ?? [];
    }

    /// <summary>動的ローダーと同じ手順で名前を探し、途中経過を文章で返す。</summary>
    public IEnumerable<string> Lookup(string name)
    {
        if (Dynamic?[DtGnuHash] is not { } address || MapAddress(address, "DT_GNU_HASH") is not (>= 0 and var at))
        {
            yield return "GNU形式のハッシュ表がありません";
            yield break;
        }
        uint Word(long offset) => (uint)(_view.ReadUInt(at + offset, 4, "GNUハッシュ") ?? 0);
        uint hash = GnuHash(name), buckets = Word(0), first = Word(4), bloomSize = Word(8), shift = Word(12);
        yield return $"ハッシュ値 0x{hash:X8}";
        if (buckets == 0 || bloomSize == 0) yield break;
        int bits = Header!.Is64 ? 64 : 32;
        long word = hash / (uint)bits % bloomSize;
        ulong bloom = _view.ReadUInt(at + 16 + word * (bits / 8), bits / 8, "ブルームフィルター") ?? 0;
        bool maybe = (bloom >> (int)(hash % (uint)bits) & bloom >> (int)((hash >> (int)(shift & 31)) % (uint)bits) & 1) != 0;
        yield return $"ブルームフィルター: {(maybe ? "あるかもしれない" : "確実にない")}";
        if (!maybe) yield break;
        long bucketAt = 16 + bloomSize * (bits / 8L);
        uint index = Word(bucketAt + hash % buckets * 4L);
        yield return $"バケット {hash % buckets} → シンボル {index}から";
        for (; index >= first && index < DynamicSymbols.Count; index++)
        {
            uint value = Word(bucketAt + (buckets + (long)(index - first)) * 4);
            if ((value | 1) == (hash | 1) && DynamicSymbols[(int)index].Name == name)
            {
                yield return $"シンボル {index} が一致: 0x{DynamicSymbols[(int)index].Value:X}";
                yield break;
            }
            if ((value & 1) != 0) break;
        }
        yield return "見つかりません";
    }
}
