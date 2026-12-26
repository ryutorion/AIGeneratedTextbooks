// 第30章 シンボル表
namespace Binlens.Core.Elf;

public sealed record ElfSymbol(string Name, ulong Value, ulong Size, byte Info, byte Other, ushort SectionIndex)
{
    public int Type => Info & 15;
    public int Binding => Info >> 4;
    public bool IsDefined => SectionIndex != 0;
}

public sealed partial class ElfFile
{
    private static readonly Func<ulong, string> SymbolBinding = Names.Of(
        (0, "LOCAL"), (1, "GLOBAL"), (2, "WEAK"), (10, "GNU_UNIQUE"));
    private static readonly Func<ulong, string> SymbolType = Names.Of(
        (0, "NOTYPE"), (1, "OBJECT"), (2, "FUNC"), (3, "SECTION"), (4, "FILE"), (6, "TLS"), (10, "GNU_IFUNC"));
    private static readonly string[] Visibilities = ["DEFAULT", "INTERNAL", "HIDDEN", "PROTECTED"];

    /// <summary>セクションから見つけた、すべてのシンボル表。</summary>
    public Node? SymbolTables => field ??= ReadSymbolTables();

    private Node? ReadSymbolTables()
    {
        var root = new Node("シンボル表", 0, 0);
        foreach (ElfSection s in Sections?.Items ?? [])
            if (s.Type is ShtSymtab or ShtDynsym && ReadSymbolSection(s, out Node? node) is not null)
                root.Add(node!);
        return root.Children.Count > 0 ? root : null;
    }

    private List<ElfSymbol>? ReadSymbolSection(ElfSection section, out Node? node)
    {
        node = null;
        // 名前の入った文字列表は、sh_linkが指すセクションにある。
        if (Sections!.Items.ElementAtOrDefault((int)section.Link) is not { } strings) return null;
        ulong count = section.Size / (ulong)(Header!.Is64 ? 24 : 16);
        return ReadSymbols(section.Name, ByteView.ToOffset(section.Offset), count,
            ByteView.ToOffset(strings.Offset), strings.Size, out node);
    }

    private List<ElfSymbol>? ReadSymbols(string title, long at, ulong count, long strings, ulong stringsSize,
        out Node? node)
    {
        node = null;
        bool is64 = Header!.Is64;
        int entry = is64 ? 24 : 16;
        long size = ByteView.TableSize(count, entry);
        if (!_view.TryGet(at, size, title, out _)) return null;
        node = new Node(title, at, size, $"{count}個");
        var items = new List<ElfSymbol>();
        for (long i = 0; i < (long)count; i++)
        {
            if (StructReader.Open(_view, at + i * entry, entry, $"[{i}]") is not { } r) break;
            string name = "";
            r.U32("st_name", v => name = v < stringsSize ? _view.ReadCString(strings + (long)v, "シンボル名") ?? "" : "");
            ulong value = 0, length = 0;
            if (!is64) { value = r.U32("st_value").Value; length = r.U32("st_size").Value; }
            byte info = r.U8("st_info", v => $"{SymbolBinding(v >> 4)} {SymbolType(v & 15)}");
            byte other = r.U8("st_other", v => Visibilities[v & 3]);
            ushort section = r.U16("st_shndx", v => v switch
                { 0 => "UNDEF（よそで定義）", 0xFFF1 => "ABS", 0xFFF2 => "COMMON", 0xFFFF => "XINDEX", _ => "" });
            if (is64) { value = r.U64("st_value"); length = r.U64("st_size"); }
            r.Node.Value = $"{(section == 0 ? "未定義" : "定義  ")} 0x{value:X8} "
                + $"{SymbolBinding((ulong)info >> 4),-6} {SymbolType(info & 15u),-7} {name}";
            node.Add(r.Node);
            items.Add(new ElfSymbol(name, value, length, info, other, section));
        }
        return items;
    }
}
