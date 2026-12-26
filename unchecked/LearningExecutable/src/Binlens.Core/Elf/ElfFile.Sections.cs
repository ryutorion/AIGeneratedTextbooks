// 第29章 セクションヘッダー
namespace Binlens.Core.Elf;

public sealed record ElfSection(int Index, string Name, uint Type, ulong Flags, ulong Address,
    ulong Offset, ulong Size, uint Link, uint Info, ulong EntrySize);
public sealed record ElfSectionTable(Node Node, IReadOnlyList<ElfSection> Items);

public sealed partial class ElfFile
{
    public const uint ShtSymtab = 2, ShtRela = 4, ShtNobits = 8, ShtRel = 9, ShtDynsym = 11;

    private static readonly Func<ulong, string> SectionType = Names.Of(
        (0, "NULL"), (1, "PROGBITS"), (ShtSymtab, "SYMTAB"), (3, "STRTAB"), (ShtRela, "RELA"), (5, "HASH"),
        (6, "DYNAMIC"), (7, "NOTE"), (ShtNobits, "NOBITS"), (ShtRel, "REL"), (ShtDynsym, "DYNSYM"),
        (14, "INIT_ARRAY"), (15, "FINI_ARRAY"), (17, "GROUP"), (18, "SYMTAB_SHNDX"), (19, "RELR"),
        (0x6FFFFFF6, "GNU_HASH"), (0x6FFFFFFD, "GNU_VERDEF"), (0x6FFFFFFE, "GNU_VERNEED"),
        (0x6FFFFFFF, "GNU_VERSYM"));

    private static readonly Func<ulong, string> SectionFlags = Names.Flags(
        (1, "WRITE"), (2, "ALLOC"), (4, "EXECINSTR"), (0x10, "MERGE"), (0x20, "STRINGS"),
        (0x40, "INFO_LINK"), (0x400, "TLS"));

    public ElfSectionTable? Sections => field ??= ReadSections();

    /// <summary>ヘッダーの16ビットに収まらない個数や番号は、0番のセクションに書かれる。</summary>
    private ElfSection? ReadSectionZero() =>
        Header is { SectionTable: not 0 } h
            && ReadSection(ByteView.ToOffset(h.SectionTable), 0) is { } zero ? zero.Section : null;

    private (Node Node, ElfSection Section, uint NameOffset)? ReadSection(long at, int index)
    {
        bool is64 = Header!.Is64;
        if (StructReader.Open(_view, at, is64 ? 64 : 40, $"[{index}]") is not { } r) return null;
        uint name = r.U32("sh_name", _ => "（名前表の中の位置）");
        uint type = r.U32("sh_type", SectionType);
        ulong flags = r.Native("sh_flags", is64, SectionFlags);
        ulong address = r.Native("sh_addr", is64, _ => "（仮想アドレス）");
        ulong offset = r.Native("sh_offset", is64, _ => "（ファイルオフセット）");
        ulong size = r.Native("sh_size", is64);
        uint link = r.U32("sh_link");
        uint info = r.U32("sh_info");
        r.Native("sh_addralign", is64);
        ulong entrySize = r.Native("sh_entsize", is64);
        return (r.Node, new ElfSection(index, "", type, flags, address, offset, size, link, info, entrySize), name);
    }

    private ElfSectionTable? ReadSections()
    {
        if (Header is not { SectionTable: not 0 } h) return null;
        if (h.SectionEntrySize < (h.Is64 ? 64 : 40))
        {
            _view.Report(0, "e_shentsize", $"{h.SectionEntrySize}バイトでは小さすぎます");
            return null;
        }
        if (ReadSectionZero() is not { } zero) return null;
        ulong count = h.SectionCount == 0 ? zero.Size : h.SectionCount;
        uint nameIndex = h.SectionNameIndex == 0xFFFF ? zero.Link : h.SectionNameIndex; // SHN_XINDEX
        long start = ByteView.ToOffset(h.SectionTable);
        long size = ByteView.TableSize(count, h.SectionEntrySize);
        if (!_view.TryGet(start, size, "セクションヘッダー", out _)) return null;

        var raw = new List<(Node Node, ElfSection Section, uint NameOffset)>();
        for (int i = 0; i < (long)count; i++)
            if (ReadSection(start + i * (long)h.SectionEntrySize, i) is { } item) raw.Add(item);
        ElfSection? names = nameIndex < raw.Count ? raw[(int)nameIndex].Section : null;

        var node = new Node("セクションヘッダー", start, size);
        var items = new List<ElfSection>();
        foreach (var (child, section, nameOffset) in raw)
        {
            string name = names is null ? "" : ReadStringFrom(names, nameOffset, "セクション名");
            child.Value = $"{name,-20} {SectionType(section.Type),-12} 0x{section.Offset:X}+0x{section.Size:X}";
            if (Containing(section) is { } holder) child.Value += $"  セグメント[{holder}]";
            node.Add(child);
            items.Add(section with { Name = name });
        }
        return new ElfSectionTable(node, items);
    }

    /// <summary>セクションを含むPT_LOADの番号。メモリに載らないセクションでは null。</summary>
    private int? Containing(ElfSection section)
    {
        if ((section.Flags & 2) == 0 || Segments is null) return null; // SHF_ALLOCがない
        for (int i = 0; i < Segments.Items.Count; i++)
        {
            ElfSegment s = Segments.Items[i];
            if (s.Type == PtLoad && section.Address >= s.Address
                && section.Address - s.Address <= s.MemorySize
                && section.Size <= s.MemorySize - (section.Address - s.Address)) return i;
        }
        return null;
    }

    private string ReadStringFrom(ElfSection table, uint offset, string what) =>
        offset < table.Size ? _view.ReadCString(ByteView.ToOffset(table.Offset + offset), what) ?? "" : "";
}
