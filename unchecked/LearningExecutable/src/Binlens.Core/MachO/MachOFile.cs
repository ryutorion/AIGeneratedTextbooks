// 第37章 Mach-Oファイルの入口：ヘッダーとロードコマンド
namespace Binlens.Core.MachO;

public sealed record LoadCommand(uint Kind, long Offset, uint Size, Node Node);
public sealed record MachOHeader(Node Node, uint CpuType, uint CpuSubtype, uint FileType, uint Flags,
    IReadOnlyList<LoadCommand> Commands);

/// <summary>Mach-Oファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class MachOFile
{
    public const uint LcSymtab = 2, LcLoadDylib = 0xC, LcIdDylib = 0xD, LcSegment64 = 0x19,
        LcCodeSignature = 0x1D, LcDyldInfo = 0x22, LcDyldInfoOnly = 0x80000022,
        LcDyldExportsTrie = 0x80000033, LcDyldChainedFixups = 0x80000034;

    private static readonly Func<ulong, string> CommandName = Names.Of(
        (LcSymtab, "LC_SYMTAB"), (0xB, "LC_DYSYMTAB"), (LcLoadDylib, "LC_LOAD_DYLIB"),
        (LcIdDylib, "LC_ID_DYLIB"), (0xE, "LC_LOAD_DYLINKER"), (LcSegment64, "LC_SEGMENT_64"),
        (0x1B, "LC_UUID"), (LcCodeSignature, "LC_CODE_SIGNATURE"), (LcDyldInfo, "LC_DYLD_INFO"),
        (0x26, "LC_FUNCTION_STARTS"), (0x29, "LC_DATA_IN_CODE"), (0x2A, "LC_SOURCE_VERSION"),
        (0x32, "LC_BUILD_VERSION"), (0x80000018, "LC_LOAD_WEAK_DYLIB"), (0x8000001C, "LC_RPATH"),
        (0x8000001F, "LC_REEXPORT_DYLIB"), (LcDyldInfoOnly, "LC_DYLD_INFO_ONLY"), (0x80000028, "LC_MAIN"),
        (LcDyldExportsTrie, "LC_DYLD_EXPORTS_TRIE"), (LcDyldChainedFixups, "LC_DYLD_CHAINED_FIXUPS"));

    public static readonly Func<ulong, string> CpuName = Names.Of((0x0100000C, "ARM64"), (0x01000007, "X86_64"));
    public static readonly Func<ulong, string> FileTypeName = Names.Of(
        (1, "MH_OBJECT"), (2, "MH_EXECUTE"), (6, "MH_DYLIB"), (7, "MH_DYLINKER"), (8, "MH_BUNDLE"), (10, "MH_DSYM"));
    private static readonly Func<ulong, string> HeaderFlags = Names.Flags(
        (0x1, "NOUNDEFS"), (0x4, "DYLDLINK"), (0x80, "TWOLEVEL"), (0x2000, "SUBSECTIONS_VIA_SYMBOLS"),
        (0x8000, "WEAK_DEFINES"), (0x10000, "BINDS_TO_WEAK"), (0x100000, "NO_REEXPORTED_DYLIBS"),
        (0x200000, "PIE"), (0x800000, "HAS_TLV_DESCRIPTORS"));

    private readonly ByteView _view;

    public MachOFile(ReadOnlyMemory<byte> data) =>
        _view = new ByteView(data, Endian.Little, Diagnostics);

    /// <summary>Universal Binaryの中の1つを、ファイル全体での位置を保ったまま開く。</summary>
    public MachOFile(ByteView slice)
    {
        Diagnostics = slice.Diagnostics;
        _view = slice.With(Endian.Little);
    }

    public Diagnostics Diagnostics { get; } = new();
    public MachOHeader? Header => field ??= ReadHeader();

    private MachOHeader? ReadHeader()
    {
        if (StructReader.Open(_view, 0, 32, "Mach-Oヘッダー") is not { } r) return null;
        uint magic = r.U32("magic", v => v == 0xFEEDFACF ? "MH_MAGIC_64" : "");
        if (magic != 0xFEEDFACF)
        {
            _view.Report(0, "magic", $"0x{magic:X8}は、対応している64ビットのリトルエンディアン形式ではありません");
            return null;
        }
        uint cpu = r.U32("cputype", CpuName);
        uint subtype = r.U32("cpusubtype");
        uint type = r.U32("filetype", FileTypeName);
        uint count = r.U32("ncmds");
        uint total = r.U32("sizeofcmds");
        uint flags = r.U32("flags", HeaderFlags);
        r.U32("reserved");

        var commands = new List<LoadCommand>();
        long at = 32, end = 32L + total;
        for (uint i = 0; i < count; i++)
        {
            if (end - at < 8 || StructReader.Open(_view, at, 8, $"[{i}]") is not { } c)
            {
                _view.Report(at, "ロードコマンド", $"{count}個のはずが、{i}個目で領域が尽きました");
                break;
            }
            uint kind = c.U32("cmd", CommandName);
            uint size = c.U32("cmdsize");
            // cmdsizeが0だと永久に進まない。8未満と8の倍数でない値も不正。
            if (size < 8 || size % 8 != 0 || size > end - at || !_view.Contains(at, size))
            {
                _view.Report(at, "cmdsize", $"0x{size:X}は不正な値です");
                break;
            }
            var node = new Node($"[{i}]", _view.Origin + at, size, CommandName(kind));
            foreach (Node field in c.Node.Children) node.Add(field);
            r.Node.Add(node);
            commands.Add(new LoadCommand(kind, at, size, node));
            at += size;
        }
        return new MachOHeader(r.Node, cpu, subtype, type, flags, commands);
    }

    private IEnumerable<LoadCommand> CommandsOf(params uint[] kinds) =>
        Header?.Commands.Where(c => kinds.Contains(c.Kind)) ?? [];

    /// <summary>ロードコマンドの本体を、cmdとcmdsizeを読み終えた状態で開く。</summary>
    private StructReader? OpenCommand(LoadCommand command, int minimum)
    {
        if (command.Size < minimum)
        {
            _view.Report(command.Offset, CommandName(command.Kind), $"{minimum}バイト必要ですが、{command.Size}バイトしかありません");
            return null;
        }
        StructReader? r = StructReader.Open(_view, command.Offset, command.Size, CommandName(command.Kind));
        r?.U32("cmd", CommandName);
        r?.U32("cmdsize");
        return r;
    }
}
