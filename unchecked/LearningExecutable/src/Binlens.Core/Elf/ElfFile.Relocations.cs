// 第34章 再配置
namespace Binlens.Core.Elf;

public sealed record ElfRelocation(string Table, ulong Address, uint Type, uint Symbol, string Name, long Addend);
public sealed record ElfRelocationTable(Node Node, IReadOnlyList<ElfRelocation> Items);

public sealed partial class ElfFile
{
    private static readonly Func<ulong, string> X64Relocation = Names.Of(
        (1, "R_X86_64_64"), (2, "R_X86_64_PC32"), (4, "R_X86_64_PLT32"), (5, "R_X86_64_COPY"),
        (6, "R_X86_64_GLOB_DAT"), (7, "R_X86_64_JUMP_SLOT"), (8, "R_X86_64_RELATIVE"), (10, "R_X86_64_32"),
        (16, "R_X86_64_DTPMOD64"), (18, "R_X86_64_TPOFF64"), (37, "R_X86_64_IRELATIVE"),
        (42, "R_X86_64_REX_GOTPCRELX"));
    private static readonly Func<ulong, string> Arm64Relocation = Names.Of(
        (257, "R_AARCH64_ABS64"), (258, "R_AARCH64_ABS32"), (261, "R_AARCH64_PREL32"),
        (275, "R_AARCH64_ADR_PREL_PG_HI21"), (277, "R_AARCH64_ADD_ABS_LO12_NC"), (283, "R_AARCH64_CALL26"),
        (286, "R_AARCH64_LDST64_ABS_LO12_NC"), (311, "R_AARCH64_ADR_GOT_PAGE"),
        (312, "R_AARCH64_LD64_GOT_LO12_NC"), (1025, "R_AARCH64_GLOB_DAT"), (1026, "R_AARCH64_JUMP_SLOT"),
        (1027, "R_AARCH64_RELATIVE"), (1030, "R_AARCH64_TLS_TPREL"));

    private string RelocationName(ulong type) => Header!.Machine switch
    {
        MachineX64 => X64Relocation(type),
        MachineArm64 => Arm64Relocation(type),
        _ => $"種類{type}",
    };

    public ElfRelocationTable? Relocations => field ??= ReadRelocations();

    private ElfRelocationTable? ReadRelocations()
    {
        if (Header is null) return null;
        var root = new Node("再配置", 0, 0);
        var items = new List<ElfRelocation>();
        if (Dynamic is { } d)
        {
            if (d[DtRela] is { } rela)
                ReadTable("DT_RELA", MapAddress(rela, "DT_RELA"), d[DtRelaSz] ?? 0, true, SymbolLabel);
            if (d[DtRel] is { } rel)
                ReadTable("DT_REL", MapAddress(rel, "DT_REL"), d[DtRelSz] ?? 0, false, SymbolLabel);
            if (d[DtJmpRel] is { } plt)
                ReadTable("DT_JMPREL", MapAddress(plt, "DT_JMPREL"), d[DtPltRelSz] ?? 0, d[DtPltRel] == DtRela, SymbolLabel);
            if (d[DtRelr] is { } relr) ReadRelr(relr, d[DtRelrSz] ?? 0, root, items);
        }
        else
        {
            foreach (ElfSection s in Sections?.Items ?? []) // .oファイル
            {
                if (s.Type is not (ShtRela or ShtRel)) continue;
                List<ElfSymbol>? symbols = Sections!.Items.ElementAtOrDefault((int)s.Link) is { } link
                    ? ReadSymbolSection(link, out _) : null;
                ReadTable(s.Name, ByteView.ToOffset(s.Offset), s.Size, s.Type == ShtRela, index =>
                    symbols?.ElementAtOrDefault((int)index) is not { } symbol ? "" : symbol.Type == 3
                        ? Sections.Items.ElementAtOrDefault(symbol.SectionIndex)?.Name ?? "" : symbol.Name);
            }
        }
        root.Value = $"{items.Count}か所";
        return items.Count > 0 ? new ElfRelocationTable(root, items) : null;

        void ReadTable(string title, long at, ulong size, bool withAddend, Func<uint, string> label)
        {
            bool is64 = Header.Is64;
            int entry = (is64 ? 8 : 4) * (withAddend ? 3 : 2);
            if (at < 0 || !_view.TryGet(at, ByteView.ToOffset(size), title, out _)) return;
            Node table = root.Add(new Node(title, at, (long)size, $"{size / (ulong)entry}か所"));
            for (long i = 0; i < (long)size / entry; i++)
            {
                if (StructReader.Open(_view, at + i * entry, entry, $"[{i}]") is not { } r) return;
                ulong address = r.Native("r_offset", is64);
                uint type = 0, symbol = 0;
                // 32ビット版は、種類8ビット＋シンボル24ビットに詰められている。
                r.Native("r_info", is64, v =>
                {
                    (type, symbol) = is64 ? ((uint)v, (uint)(v >> 32)) : ((uint)v & 0xFF, (uint)v >> 8);
                    return $"種類 {type}, シンボル {symbol}";
                });
                long addend = !withAddend ? 0 : is64 ? (long)r.U64("r_addend").Value : (int)r.U32("r_addend").Value;
                string name = label(symbol);
                string offset = addend == 0 ? "" : $"{(addend < 0 ? "-" : "+")} 0x{(addend < 0 ? 0 - (ulong)addend : (ulong)addend):X}";
                r.Node.Value = string.Join(' ', ((string[])[$"0x{address:X}", RelocationName(type), name, offset]).Where(t => t != ""));
                table.Add(r.Node);
                items.Add(new ElfRelocation(title, address, type, symbol, name, addend));
            }
        }
    }

    /// <summary>RELR：相対再配置だけを、アドレスとビットマップで圧縮した形式。</summary>
    private void ReadRelr(ulong address, ulong size, Node root, List<ElfRelocation> items)
    {
        bool is64 = Header!.Is64;
        int word = is64 ? 8 : 4;
        if (MapAddress(address, "DT_RELR") is not (>= 0 and var at)
            || StructReader.Open(_view, at, ByteView.ToOffset(size), "DT_RELR") is not { } r) return;
        root.Add(r.Node);
        ulong where = 0;
        while (r.Remaining >= word)
        {
            var found = new List<ulong>();
            r.Native("項目", is64, v =>
            {
                if ((v & 1) == 0) { found.Add(v); where = v + (ulong)word; return "アドレス"; }
                for (int bit = 1; bit < word * 8; bit++)
                    if ((v >> bit & 1) != 0) found.Add(where + (ulong)((bit - 1) * word));
                where += (ulong)((word * 8 - 1) * word);
                return $"ビットマップ: {string.Join(", ", found.Select(f => $"0x{f:X}"))}";
            });
            foreach (ulong f in found) items.Add(new ElfRelocation("DT_RELR", f, 0, 0, "（相対）", 0));
        }
    }
}
