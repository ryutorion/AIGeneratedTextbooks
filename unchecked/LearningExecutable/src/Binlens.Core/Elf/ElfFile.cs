// 第27章 ELFファイルの入口：ELFヘッダー
namespace Binlens.Core.Elf;

public sealed record ElfHeader(Node Node, bool Is64, ushort Type, ushort Machine, ulong Entry,
    ulong SegmentTable, ulong SectionTable, ushort SegmentEntrySize, ushort SegmentCount,
    ushort SectionEntrySize, ushort SectionCount, ushort SectionNameIndex);

/// <summary>ELFファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class ElfFile
{
    public const ushort MachineX86 = 3, MachineX64 = 62, MachineArm64 = 183;

    public static readonly Func<ulong, string> MachineName = Names.Of(
        (MachineX86, "x86"), (MachineX64, "x64"), (MachineArm64, "AArch64"), (243, "RISC-V"));

    private static readonly Func<ulong, string> TypeName = Names.Of(
        (1, "ET_REL"), (2, "ET_EXEC"), (3, "ET_DYN"), (4, "ET_CORE"));

    private readonly ByteView _view;

    public ElfFile(ReadOnlyMemory<byte> data)
    {
        // e_ident[5]がエンディアンを決める。1バイトずつ並んだe_identは、どちらでも同じに読める。
        bool big = data.Length > 5 && data.Span[5] == 2;
        _view = new ByteView(data, big ? Endian.Big : Endian.Little, Diagnostics);
    }

    public Diagnostics Diagnostics { get; } = new();
    public ElfHeader? Header => field ??= ReadHeader();

    private ElfHeader? ReadHeader()
    {
        if (_view.ReadUInt(4, 1, "EI_CLASS") is not { } kind) return null;
        bool is64 = kind == 2;
        if (StructReader.Open(_view, 0, is64 ? 64 : 52, "ELFヘッダー") is not { } r) return null;
        bool valid = false;
        r.Bytes("EI_MAG", 4, b => (valid = b is [0x7F, (byte)'E', (byte)'L', (byte)'F'])
            ? "7F \"ELF\"" : "不正なマジック");
        r.U8("EI_CLASS", Names.Of((1, "32ビット"), (2, "64ビット")));
        byte data = r.U8("EI_DATA", Names.Of((1, "リトルエンディアン"), (2, "ビッグエンディアン")));
        r.U8("EI_VERSION");
        r.U8("EI_OSABI", Names.Of((0, "System V"), (3, "GNU/Linux")));
        r.U8("EI_ABIVERSION");
        r.Bytes("EI_PAD", 7);
        if (!valid || kind is not (1 or 2) || data is not (1 or 2))
        {
            _view.Report(0, "e_ident", "マジック、クラス、エンディアンのどれかが不正です");
            return null;
        }
        ushort type = r.U16("e_type", TypeName);
        ushort machine = r.U16("e_machine", MachineName);
        r.U32("e_version");
        ulong entry = r.Native("e_entry", is64, _ => "（仮想アドレス）");
        ulong phoff = r.Native("e_phoff", is64, _ => "（ファイルオフセット）");
        ulong shoff = r.Native("e_shoff", is64, _ => "（ファイルオフセット）");
        r.U32("e_flags");
        r.U16("e_ehsize");
        ushort phentsize = r.U16("e_phentsize");
        ushort phnum = r.U16("e_phnum");
        ushort shentsize = r.U16("e_shentsize");
        ushort shnum = r.U16("e_shnum");
        ushort shstrndx = r.U16("e_shstrndx");
        return new ElfHeader(r.Node, is64, type, machine, entry, phoff, shoff,
            phentsize, phnum, shentsize, shnum, shstrndx);
    }
}
