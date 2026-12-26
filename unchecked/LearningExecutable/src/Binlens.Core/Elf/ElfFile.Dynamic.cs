// 第31章 動的セクション（セグメントだけを使って読む）
namespace Binlens.Core.Elf;

public sealed record ElfDynamic(Node Node, IReadOnlyList<(ulong Tag, ulong Value)> Items,
    IReadOnlyList<string> Needed, string? SoName)
{
    public ulong? this[ulong tag]
    {
        get
        {
            foreach (var item in Items) if (item.Tag == tag) return item.Value;
            return null;
        }
    }
}

public sealed partial class ElfFile
{
    public const ulong DtNeeded = 1, DtPltRelSz = 2, DtPltGot = 3, DtHash = 4, DtStrTab = 5, DtSymTab = 6,
        DtRela = 7, DtRelaSz = 8, DtStrSz = 10, DtSoName = 14, DtRel = 17, DtRelSz = 18, DtPltRel = 20,
        DtJmpRel = 23, DtBindNow = 24, DtFlags = 30, DtRelrSz = 35, DtRelr = 36, DtGnuHash = 0x6FFFFEF5,
        DtVerSym = 0x6FFFFFF0, DtFlags1 = 0x6FFFFFFB, DtVerDef = 0x6FFFFFFC, DtVerDefNum = 0x6FFFFFFD,
        DtVerNeed = 0x6FFFFFFE, DtVerNeedNum = 0x6FFFFFFF;

    private static readonly Func<ulong, string> DynamicTag = Names.Of(
        (0, "DT_NULL"), (DtNeeded, "DT_NEEDED"), (DtPltRelSz, "DT_PLTRELSZ"), (DtPltGot, "DT_PLTGOT"),
        (DtHash, "DT_HASH"), (DtStrTab, "DT_STRTAB"), (DtSymTab, "DT_SYMTAB"), (DtRela, "DT_RELA"),
        (DtRelaSz, "DT_RELASZ"), (9, "DT_RELAENT"), (DtStrSz, "DT_STRSZ"), (11, "DT_SYMENT"),
        (12, "DT_INIT"), (13, "DT_FINI"), (DtSoName, "DT_SONAME"), (15, "DT_RPATH"), (DtRel, "DT_REL"),
        (DtRelSz, "DT_RELSZ"), (19, "DT_RELENT"), (DtPltRel, "DT_PLTREL"), (21, "DT_DEBUG"),
        (22, "DT_TEXTREL"), (DtJmpRel, "DT_JMPREL"), (DtBindNow, "DT_BIND_NOW"), (25, "DT_INIT_ARRAY"),
        (26, "DT_FINI_ARRAY"), (27, "DT_INIT_ARRAYSZ"), (28, "DT_FINI_ARRAYSZ"), (29, "DT_RUNPATH"),
        (DtFlags, "DT_FLAGS"), (DtRelrSz, "DT_RELRSZ"), (DtRelr, "DT_RELR"), (37, "DT_RELRENT"),
        (DtGnuHash, "DT_GNU_HASH"), (DtVerSym, "DT_VERSYM"), (0x6FFFFFF9, "DT_RELACOUNT"),
        (0x6FFFFFFA, "DT_RELCOUNT"), (DtFlags1, "DT_FLAGS_1"), (DtVerDef, "DT_VERDEF"),
        (DtVerDefNum, "DT_VERDEFNUM"), (DtVerNeed, "DT_VERNEED"), (DtVerNeedNum, "DT_VERNEEDNUM"));

    private static readonly Func<ulong, string> Flags1 = Names.Flags((1, "NOW"), (0x08000000, "PIE"));

    public ElfDynamic? Dynamic => field ??= ReadDynamic();

    private ElfDynamic? ReadDynamic()
    {
        if (Segments?.Items.FirstOrDefault(s => s.Type == PtDynamic) is not { } segment) return null;
        bool is64 = Header!.Is64;
        int entry = is64 ? 16 : 8;
        long at = ByteView.ToOffset(segment.Offset);
        if (!_view.TryGet(at, ByteView.ToOffset(segment.FileSize), "動的セクション", out _)) return null;
        var node = new Node("動的セクション", at, (long)segment.FileSize);
        var items = new List<(ulong Tag, ulong Value)>();
        for (ulong i = 0; i < segment.FileSize / (ulong)entry; i++)
        {
            if (StructReader.Open(_view, at + (long)i * entry, entry, $"[{i}]") is not { } r) break;
            ulong tag = r.Native("d_tag", is64, DynamicTag);
            ulong value = r.Native("d_un", is64);
            r.Node.Value = $"{DynamicTag(tag),-16} 0x{value:X}";
            node.Add(r.Node);
            if (tag == 0) break; // DT_NULLが終端。以降は予備の領域
            items.Add((tag, value));
        }
        // 文字列表はタグの順序と関係なく現れるので、全部読み終えてから名前を解決する。
        var needed = new List<string>();
        string? soName = null;
        var table = new ElfDynamic(node, items, needed, null);
        for (int i = 0; i < items.Count; i++)
        {
            var (tag, value) = items[i];
            if (tag == DtFlags1) node.Children[i].Value += $" {Flags1(value)}";
            if (tag is not (DtNeeded or DtSoName or 15 or 29)) continue;
            string name = ReadDynamicString(table, value);
            node.Children[i].Value += $" {name}";
            if (tag == DtNeeded) needed.Add(name);
            if (tag == DtSoName) soName = name;
        }
        return table with { SoName = soName };
    }

    private string ReadDynamicString(ElfDynamic dynamic, ulong offset)
    {
        if (dynamic[DtStrTab] is not { } table || offset >= (dynamic[DtStrSz] ?? 0)) return "（範囲外）";
        return MapAddress(table, "DT_STRTAB") is >= 0 and var at
            ? _view.ReadCString(at + ByteView.ToOffset(offset), "動的文字列") ?? "" : "";
    }
}
