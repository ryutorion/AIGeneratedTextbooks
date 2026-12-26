// 第43章 dyldの情報（chained fixups）
namespace Binlens.Core.MachO;

public sealed record MachOChainedFixups(Node Node, IReadOnlyList<MachOFixup> Fixups);

public sealed partial class MachOFile
{
    private static readonly Func<ulong, string> PointerFormatName = Names.Of(
        (1, "ARM64E"), (2, "64"), (6, "64_OFFSET"), (9, "ARM64E_USERLAND"), (12, "ARM64E_USERLAND24"));

    public MachOChainedFixups? ChainedFixups => field ??= ReadChainedFixups();

    /// <summary>__LINKEDITの中の一部分を指すだけの、共通の形のコマンド。</summary>
    private ByteView? OpenLinkEdit(uint kind, string what)
    {
        if (CommandsOf(kind).FirstOrDefault() is not { } command || OpenCommand(command, 16) is not { } r) return null;
        uint offset = r.U32("dataoff", _ => "（ファイルオフセット）");
        uint size = r.U32("datasize");
        return size == 0 ? null : _view.Slice(offset, size, what);
    }

    private MachOChainedFixups? ReadChainedFixups()
    {
        if (OpenLinkEdit(LcDyldChainedFixups, "chained fixups") is not { } area
            || StructReader.Open(area, 0, 28, "chained fixupsヘッダー") is not { } r) return null;
        r.U32("fixups_version");
        uint starts = r.U32("starts_offset", _ => "（この領域からの相対）");
        uint imports = r.U32("imports_offset", _ => "（この領域からの相対）");
        uint symbols = r.U32("symbols_offset", _ => "（この領域からの相対）");
        uint count = r.U32("imports_count");
        uint format = r.U32("imports_format", Names.Of((1, "IMPORT"), (2, "IMPORT_ADDEND"), (3, "IMPORT_ADDEND64")));
        uint compression = r.U32("symbols_format", v => v == 0 ? "無圧縮" : "圧縮");
        if (compression != 0) { area.Report(24, "symbols_format", "圧縮された名前には未対応です"); return null; }

        var names = ReadChainedImports(area, r.Node, imports, symbols, count, format);
        var fixups = new List<MachOFixup>();
        if (area.ReadUInt(starts, 4, "seg_count") is not { } segments
            || StructReader.Open(area, starts, 4 + (long)segments * 4, "セグメントごとの開始位置") is not { } s)
            return new MachOChainedFixups(r.Node, fixups);
        r.Node.Add(s.Node);
        s.U32("seg_count");
        for (uint i = 0; i < segments; i++)
        {
            uint offset = s.U32($"seg_info_offset[{i}]", v => (v == 0 ? "書き換えなし" : "") +
                $" {Segments?.Items.ElementAtOrDefault((int)i)?.Name}");
            if (offset != 0) ReadChainStarts(area, starts + (long)offset, names, s.Node.Children[^1], fixups);
        }
        return new MachOChainedFixups(r.Node, fixups);
    }

    private List<(string Name, int Library, long Addend)> ReadChainedImports(
        ByteView area, Node parent, uint offset, uint symbols, uint count, uint format)
    {
        var names = new List<(string, int, long)>();
        int entry = format switch { 1 => 4, 2 => 8, 3 => 16, _ => 0 };
        if (entry == 0) { area.Report(20, "imports_format", $"未対応の形式{format}です"); return names; }
        if (StructReader.Open(area, offset, count * (long)entry, "インポート") is not { } r) return names;
        parent.Add(r.Node);
        for (uint i = 0; i < count; i++)
        {
            string name = "";
            int library = 0;
            long addend = 0;
            if (format == 3)
            {
                r.U64($"[{i}]", v => Describe((int)(short)(v & 0xFFFF), v >> 32));
                addend = (long)r.U64("addend").Value;
            }
            else
            {
                r.U32($"[{i}]", v => Describe((sbyte)(v & 0xFF), v >> 9));
                if (format == 2) addend = (int)r.U32("addend").Value;
            }
            names.Add((name, library, addend));

            string Describe(int ordinal, ulong nameOffset)
            {
                library = ordinal;
                name = area.ReadCString(symbols + (long)nameOffset, "インポート名") ?? "";
                return $"{name} ← {LibraryName(ordinal)}";
            }
        }
        return names;
    }

    private void ReadChainStarts(ByteView area, long at, List<(string Name, int Library, long Addend)> names,
        Node parent, List<MachOFixup> fixups)
    {
        if (area.ReadUInt(at + 20, 2, "page_count") is not { } pages
            || StructReader.Open(area, at, 22 + (long)pages * 2, "開始位置の表") is not { } r) return;
        parent.Add(r.Node);
        r.U32("size");
        ushort pageSize = r.U16("page_size");
        ushort format = r.U16("pointer_format", PointerFormatName);
        ulong segmentOffset = r.U64("segment_offset", _ => "（Mach-Oヘッダーからの相対アドレス）");
        r.U32("max_valid_pointer");
        r.U16("page_count");
        if (format is not (2 or 6)) { area.Report(at + 6, "pointer_format", $"{PointerFormatName(format)}には未対応です"); return; }
        for (ulong page = 0; page < pages; page++)
        {
            ushort start = r.U16($"page_start[{page}]", v => v == 0xFFFF ? "このページに書き換えなし" : "");
            if (start == 0xFFFF) continue;
            if ((start & 0x8000) != 0) { area.Report(at, "page_start", "1ページに複数の鎖がある形式には未対応です"); return; }
            ulong pageAddress = BaseAddress + segmentOffset + page * pageSize;
            WalkChain(pageAddress, start, pageSize, format, names, r.Node.Children[^1], fixups);
        }
    }

    /// <summary>ポインター自身に埋め込まれた「次までの距離」をたどる。</summary>
    private void WalkChain(ulong pageAddress, uint start, uint pageSize, ushort format,
        List<(string Name, int Library, long Addend)> names, Node parent, List<MachOFixup> fixups)
    {
        // nextは0以上なので、必ず前へ進むか終わる。ページを出たら不正。
        for (uint offset = start; offset < pageSize;)
        {
            ulong address = pageAddress + offset;
            if (AddressToOffset(address) is not { } at || _view.ReadUInt(at, 8, "鎖のポインター") is not { } raw) return;
            uint next = (uint)(raw >> 51 & 0xFFF) * 4;
            MachOFixup fixup;
            string text;
            if (raw >> 63 != 0)
            {
                int ordinal = (int)(raw & 0xFFFFFF);
                if (ordinal >= names.Count) { _view.Report(at, "鎖のポインター", $"インポート{ordinal}はありません"); return; }
                var (name, library, addend) = names[ordinal];
                fixup = new MachOFixup(address, name, library, addend + (long)(raw >> 24 & 0xFF));
                text = $"0x{address:X} バインド {name}";
            }
            else
            {
                ulong target = (raw & 0xFFFFFFFFF) + (format == 6 ? BaseAddress : 0);
                fixup = new MachOFixup(address, null, 0, (long)target);
                text = $"0x{address:X} リベース → 0x{target:X}";
            }
            if (!AddFixup(fixups, fixup, at)) return;
            parent.Add(new Node(text, _view.Origin + at, 8, $"0x{raw:X16}, 次まで{next}バイト"));
            if (next == 0) return;
            offset += next;
        }
        _view.Report(0, "鎖のポインター", $"0x{pageAddress:X}のページから鎖がはみ出しています");
    }
}
