// 第28章 プログラムヘッダー（セグメント）
namespace Binlens.Core.Elf;

public sealed record ElfSegment(uint Type, uint Flags, ulong Offset, ulong Address,
    ulong FileSize, ulong MemorySize, ulong Alignment);
public sealed record ElfSegmentTable(Node Node, IReadOnlyList<ElfSegment> Items);

public sealed partial class ElfFile
{
    public const uint PtLoad = 1, PtDynamic = 2, PtInterp = 3, PtGnuRelro = 0x6474E552;

    public static readonly Func<ulong, string> SegmentType = Names.Of(
        (0, "PT_NULL"), (PtLoad, "PT_LOAD"), (PtDynamic, "PT_DYNAMIC"), (PtInterp, "PT_INTERP"),
        (4, "PT_NOTE"), (6, "PT_PHDR"), (7, "PT_TLS"), (0x6474E550, "PT_GNU_EH_FRAME"),
        (0x6474E551, "PT_GNU_STACK"), (PtGnuRelro, "PT_GNU_RELRO"), (0x6474E553, "PT_GNU_PROPERTY"));

    private static readonly Func<ulong, string> SegmentFlags = Names.Flags((4, "R"), (2, "W"), (1, "X"));

    public ElfSegmentTable? Segments => field ??= ReadSegments();

    private ElfSegmentTable? ReadSegments()
    {
        if (Header is not { SegmentTable: not 0 } h) return null; // .oファイルにはない
        bool is64 = h.Is64;
        int minimum = is64 ? 56 : 32;
        if (h.SegmentEntrySize < minimum)
        {
            _view.Report(0, "e_phentsize", $"{minimum}バイト以上のはずが{h.SegmentEntrySize}バイトです");
            return null;
        }
        ulong count = h.SegmentCount;
        if (count == 0xFFFF && ReadSectionZero() is { } zero) count = zero.Info; // 第29章
        long start = ByteView.ToOffset(h.SegmentTable);
        long size = ByteView.TableSize(count, h.SegmentEntrySize);
        if (!_view.TryGet(start, size, "プログラムヘッダー", out _)) return null;
        var node = new Node("プログラムヘッダー", start, size);
        var items = new List<ElfSegment>();
        for (long i = 0; i < (long)count; i++)
        {
            if (StructReader.Open(_view, start + i * h.SegmentEntrySize, minimum, $"[{i}]") is not { } r) break;
            uint type = r.U32("p_type", SegmentType);
            uint flags = is64 ? r.U32("p_flags", SegmentFlags) : 0u;
            ulong offset = r.Native("p_offset", is64, _ => "（ファイルオフセット）");
            ulong address = r.Native("p_vaddr", is64, _ => "（仮想アドレス）");
            r.Native("p_paddr", is64);
            ulong fileSize = r.Native("p_filesz", is64);
            ulong memorySize = r.Native("p_memsz", is64);
            if (!is64) flags = r.U32("p_flags", SegmentFlags); // 32ビット版では位置が違う
            ulong align = r.Native("p_align", is64);
            r.Node.Value = $"{SegmentType(type),-15} {SegmentFlags(flags),-9} "
                + $"ファイル 0x{offset:X}+0x{fileSize:X}, メモリ 0x{address:X}+0x{memorySize:X}";
            if (fileSize != 0 && !_view.Contains(ByteView.ToOffset(offset), ByteView.ToOffset(fileSize)))
                _view.Report(r.Node.Offset, $"セグメント[{i}]", "中身がファイルに収まりません");
            node.Add(r.Node);
            items.Add(new ElfSegment(type, flags, offset, address, fileSize, memorySize, align));
        }
        return new ElfSegmentTable(node, items);
    }

    /// <summary>仮想アドレスをファイルオフセットに変換する。PT_LOADだけを使う。</summary>
    public long? AddressToOffset(ulong address)
    {
        foreach (ElfSegment s in Segments?.Items ?? [])
            if (s.Type == PtLoad && address >= s.Address && address - s.Address < s.FileSize)
                return ByteView.ToOffset(s.Offset + (address - s.Address));
        return null;
    }

    private long MapAddress(ulong address, string what)
    {
        if (AddressToOffset(address) is { } at) return at;
        Diagnostics.Add(0, what, $"仮想アドレス 0x{address:X}に対応するファイル上の位置がありません");
        return -1;
    }
}
