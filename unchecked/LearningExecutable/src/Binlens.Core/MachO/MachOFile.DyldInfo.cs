// 第42章 dyldの情報（旧方式：オペコード）
namespace Binlens.Core.MachO;

/// <summary>Symbol が null ならリベース（自分の中へのポインター）、そうでなければバインド。</summary>
public sealed record MachOFixup(ulong Address, string? Symbol, int Library, long Addend);
public sealed record MachODyldInfo(Node Node, IReadOnlyList<MachOFixup> Fixups, long ExportOffset, long ExportSize);

public sealed partial class MachOFile
{
    private const int MaxFixups = 1_000_000;

    public MachODyldInfo? DyldInfo => field ??= ReadDyldInfo();

    private MachODyldInfo? ReadDyldInfo()
    {
        if (CommandsOf(LcDyldInfo, LcDyldInfoOnly).FirstOrDefault() is not { } command
            || OpenCommand(command, 48) is not { } r) return null;
        var areas = new List<(string Title, uint Offset, uint Size)>();
        foreach (string name in (string[])["rebase", "bind", "weak_bind", "lazy_bind", "export"])
        {
            uint offset = r.U32(name + "_off", v => v == 0 ? "（なし）" : "（ファイルオフセット）");
            uint size = r.U32(name + "_size");
            areas.Add((name, offset, size));
        }
        var fixups = new List<MachOFixup>();
        foreach (var (title, offset, size) in areas.Take(4))
        {
            if (size == 0 || !_view.TryGet(offset, size, title, out _)) continue;
            Node node = r.Node.Add(new Node(title, _view.Origin + offset, size));
            if (title == "rebase") RunRebase(node, offset, (long)offset + size, fixups);
            else RunBind(node, offset, (long)offset + size, title == "lazy_bind", fixups);
        }
        return new MachODyldInfo(r.Node, fixups, areas[4].Offset, areas[4].Size);
    }

    private ulong SegmentAddress(int index, long at)
    {
        if (Segments?.Items.ElementAtOrDefault(index) is { } s) return s.Address;
        _view.Report(at, "dyldの情報", $"セグメント{index}はありません");
        return 0;
    }

    /// <summary>書き換え先がどのセグメントにも入らなければ、診断を残して false。</summary>
    private bool AddFixup(List<MachOFixup> fixups, MachOFixup fixup, long at)
    {
        bool inside = Segments?.Items.Any(s =>
            fixup.Address >= s.Address && fixup.Address - s.Address < s.MemorySize) ?? false;
        if (!inside) { _view.Report(at, "dyldの情報", $"0x{fixup.Address:X}はどのセグメントにもありません"); return false; }
        if (fixups.Count >= MaxFixups) { _view.Report(at, "dyldの情報", "書き換えの個数が多すぎます"); return false; }
        fixups.Add(fixup);
        return true;
    }

    private void RunRebase(Node node, long start, long end, List<MachOFixup> fixups)
    {
        ulong address = 0;
        for (long at = start; at < end;)
        {
            long from = at;
            if (_view.ReadUInt(at++, 1, "リベースのオペコード") is not { } b) return;
            int immediate = (int)(b & 0x0F);
            bool ok = true;
            ulong Uleb() { ulong? v = Leb128.ReadUnsigned(_view, ref at, end, "リベースの値"); ok &= v is not null; return v ?? 0; }
            void Repeat(ulong times, ulong step)
            {
                for (ulong i = 0; ok && i < times; i++, address += step)
                    ok = AddFixup(fixups, new MachOFixup(address, null, 0, 0), from);
            }
            string text;
            switch (b & 0xF0)
            {
                case 0x00: node.Add(new Node("DONE", _view.Origin + from, 1)); return;
                case 0x10: text = $"SET_TYPE {immediate}"; break;
                case 0x20: address = SegmentAddress(immediate, from) + Uleb(); text = $"SET_SEGMENT_AND_OFFSET → 0x{address:X}"; break;
                case 0x30: address += Uleb(); text = $"ADD_ADDR → 0x{address:X}"; break;
                case 0x40: address += (ulong)immediate * 8; text = $"ADD_ADDR_IMM_SCALED → 0x{address:X}"; break;
                case 0x50: text = $"DO_REBASE {immediate}回（0x{address:X}から）"; Repeat((ulong)immediate, 8); break;
                case 0x60: { ulong n = Uleb(); text = $"DO_REBASE {n}回（0x{address:X}から）"; Repeat(n, 8); break; }
                case 0x70: { text = $"DO_REBASE 1回（0x{address:X}）して進む"; ulong skip = Uleb(); Repeat(1, 8 + skip); break; }
                case 0x80: { ulong n = Uleb(), skip = Uleb(); text = $"DO_REBASE {n}回、{skip}バイトおき"; Repeat(n, 8 + skip); break; }
                default: _view.Report(from, "リベース", $"未知のオペコード0x{b:X2}"); return;
            }
            node.Add(new Node(text, _view.Origin + from, at - from));
            if (!ok) return;
        }
    }

    private void RunBind(Node node, long start, long end, bool lazy, List<MachOFixup> fixups)
    {
        ulong address = 0;
        string symbol = "";
        int library = 0;
        long addend = 0;
        for (long at = start; at < end;)
        {
            long from = at;
            if (_view.ReadUInt(at++, 1, "バインドのオペコード") is not { } b) return;
            int immediate = (int)(b & 0x0F);
            bool ok = true;
            ulong Uleb() { ulong? v = Leb128.ReadUnsigned(_view, ref at, end, "バインドの値"); ok &= v is not null; return v ?? 0; }
            void Bind(ulong step)
            {
                ok = ok && AddFixup(fixups, new MachOFixup(address, symbol, library, addend), from);
                address += step;
            }
            string text;
            switch (b & 0xF0)
            {
                case 0x00:
                    node.Add(new Node("DONE", _view.Origin + from, 1));
                    if (lazy) continue; // 遅延バインドでは、1件ごとの区切りとして現れる
                    return;
                case 0x10: library = immediate; text = $"SET_DYLIB_ORDINAL {LibraryName(library)}"; break;
                case 0x20: library = (int)Uleb(); text = $"SET_DYLIB_ORDINAL {LibraryName(library)}"; break;
                case 0x30: library = immediate == 0 ? 0 : immediate - 16; text = $"SET_DYLIB_SPECIAL {LibraryName(library)}"; break;
                case 0x40:
                    if (_view.ReadCString(at, "シンボル名") is not { } name) return;
                    symbol = name;
                    at += System.Text.Encoding.UTF8.GetByteCount(name) + 1;
                    text = $"SET_SYMBOL {name}";
                    break;
                case 0x50: text = $"SET_TYPE {immediate}"; break;
                case 0x60:
                    if (Leb128.ReadSigned(_view, ref at, end, "加算値") is not { } a) return;
                    addend = a;
                    text = $"SET_ADDEND {addend}";
                    break;
                case 0x70: address = SegmentAddress(immediate, from) + Uleb(); text = $"SET_SEGMENT_AND_OFFSET → 0x{address:X}"; break;
                case 0x80: address += Uleb(); text = $"ADD_ADDR → 0x{address:X}"; break;
                case 0x90: text = $"DO_BIND 0x{address:X} ← {symbol}"; Bind(8); break;
                case 0xA0: { text = $"DO_BIND 0x{address:X} ← {symbol} して進む"; ulong skip = Uleb(); Bind(8 + skip); break; }
                case 0xB0: text = $"DO_BIND 0x{address:X} ← {symbol} して進む"; Bind(8 + (ulong)immediate * 8); break;
                case 0xC0:
                {
                    ulong n = Uleb(), skip = Uleb();
                    text = $"DO_BIND {n}回、{skip}バイトおき ← {symbol}";
                    for (ulong i = 0; ok && i < n; i++) Bind(8 + skip);
                    break;
                }
                default: _view.Report(from, "バインド", $"未対応のオペコード0x{b:X2}"); return;
            }
            node.Add(new Node(text, _view.Origin + from, at - from));
            if (!ok) return;
        }
    }
}
