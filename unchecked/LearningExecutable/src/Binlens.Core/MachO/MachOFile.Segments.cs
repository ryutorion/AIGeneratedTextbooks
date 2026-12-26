// 第38章 セグメントとセクション
using System.Text;

namespace Binlens.Core.MachO;

public sealed record MachOSection(string Segment, string Name, ulong Address, ulong Size, uint Offset, uint Flags);
public sealed record MachOSegment(string Name, ulong Address, ulong MemorySize, ulong FileOffset, ulong FileSize,
    uint Protection, IReadOnlyList<MachOSection> Sections);
public sealed record MachOSegmentTable(Node Node, IReadOnlyList<MachOSegment> Items);

public sealed partial class MachOFile
{
    private static readonly Func<ulong, string> ProtectionName = Names.Flags((1, "R"), (2, "W"), (4, "X"));
    private static readonly Func<ulong, string> SectionTypeName = Names.Of(
        (0, "S_REGULAR"), (1, "S_ZEROFILL"), (2, "S_CSTRING_LITERALS"), (6, "S_NON_LAZY_SYMBOL_POINTERS"),
        (7, "S_LAZY_SYMBOL_POINTERS"), (8, "S_SYMBOL_STUBS"), (9, "S_MOD_INIT_FUNC_POINTERS"),
        (0x12, "S_THREAD_LOCAL_ZEROFILL"), (0x13, "S_THREAD_LOCAL_VARIABLES"));

    public MachOSegmentTable? Segments => field ??= ReadSegments();

    /// <summary>16バイト固定の名前。16文字ちょうどなら、終端の0はない。</summary>
    private static string FixedName(byte[] bytes) => Encoding.UTF8.GetString(bytes).TrimEnd('\0');

    private MachOSegmentTable? ReadSegments()
    {
        if (Header is null) return null;
        var root = new Node("セグメント", 0, 0);
        var items = new List<MachOSegment>();
        foreach (LoadCommand command in CommandsOf(LcSegment64))
        {
            if (OpenCommand(command, 72) is not { } r) continue;
            string name = "";
            r.Bytes("segname", 16, b => name = FixedName(b));
            ulong address = r.U64("vmaddr", _ => "（仮想アドレス）");
            ulong memorySize = r.U64("vmsize");
            ulong fileOffset = r.U64("fileoff", _ => "（ファイルオフセット）");
            ulong fileSize = r.U64("filesize");
            r.U32("maxprot", ProtectionName);
            uint protection = r.U32("initprot", ProtectionName);
            uint count = r.U32("nsects");
            r.U32("flags");
            r.Node.Value = $"{name,-13} {ProtectionName(protection),-9} "
                + $"ファイル 0x{fileOffset:X}+0x{fileSize:X}, メモリ 0x{address:X}+0x{memorySize:X}";
            if (count > r.Remaining / 80)
                _view.Report(command.Offset, name, $"セクションが{count}個と書かれていますが、コマンドに収まりません");
            if (!_view.Contains(ByteView.ToOffset(fileOffset), ByteView.ToOffset(fileSize)))
                _view.Report(command.Offset, name, "中身がファイルに収まりません");
            var sections = new List<MachOSection>();
            long at = command.Offset + 72;
            for (uint i = 0; i < count && r.Remaining - i * 80L >= 80; i++, at += 80)
            {
                if (StructReader.Open(_view, at, 80, $"セクション[{i}]") is not { } s) break;
                string section = "", owner = "";
                s.Bytes("sectname", 16, b => section = FixedName(b));
                s.Bytes("segname", 16, b => owner = FixedName(b));
                ulong sectionAddress = s.U64("addr", _ => "（仮想アドレス）");
                ulong size = s.U64("size");
                uint offset = s.U32("offset", _ => "（ファイルオフセット）");
                s.U32("align", v => $"（2の{v}乗）");
                s.U32("reloff");
                s.U32("nreloc");
                uint flags = s.U32("flags", v => SectionTypeName(v & 0xFF));
                s.U32("reserved1");
                s.U32("reserved2");
                s.U32("reserved3");
                s.Node.Value = $"{owner},{section} 0x{offset:X}+0x{size:X}";
                r.Node.Add(s.Node);
                sections.Add(new MachOSection(owner, section, sectionAddress, size, offset, flags));
            }
            root.Add(r.Node);
            items.Add(new MachOSegment(name, address, memorySize, fileOffset, fileSize, protection, sections));
        }
        return new MachOSegmentTable(root, items);
    }

    public long? AddressToOffset(ulong address)
    {
        foreach (MachOSegment s in Segments?.Items ?? [])
            if (address >= s.Address && address - s.Address < s.FileSize)
                return ByteView.ToOffset(s.FileOffset + (address - s.Address));
        return null;
    }

    /// <summary>Mach-Oヘッダーが置かれる仮想アドレス。位置を持つ値の多くは、ここからの相対値。</summary>
    public ulong BaseAddress =>
        Segments?.Items.FirstOrDefault(s => s.FileOffset == 0 && s.FileSize != 0)?.Address ?? 0;
}
