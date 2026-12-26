// 第9章 COFFファイルヘッダー
namespace Binlens.Core.Pe;

public sealed record CoffHeader(Node Node, ushort Machine, int SectionCount, long OptionalOffset,
    int OptionalSize, ushort Characteristics)
{
    public bool IsDll => (Characteristics & 0x2000) != 0;
}

public sealed partial class PeFile
{
    public const ushort MachineX86 = 0x014C, MachineX64 = 0x8664, MachineArm64 = 0xAA64;

    public static readonly Func<ulong, string> MachineName = Names.Of(
        (MachineX86, "x86"), (MachineX64, "x64"), (MachineArm64, "Arm64"),
        (0xA641, "Arm64EC"), (0xA64E, "Arm64X"), (0x01C4, "Arm（Thumb-2）"), (0, "不問"));

    private static readonly Func<ulong, string> CoffFlags = Names.Flags(
        (0x0001, "RELOCS_STRIPPED"), (0x0002, "EXECUTABLE_IMAGE"), (0x0020, "LARGE_ADDRESS_AWARE"),
        (0x0100, "32BIT_MACHINE"), (0x0200, "DEBUG_STRIPPED"), (0x1000, "SYSTEM"), (0x2000, "DLL"));

    public CoffHeader? Coff => field ??= ReadCoff();

    private CoffHeader? ReadCoff()
    {
        if (Dos is null) return null;
        long start = Dos.PeOffset + 4;
        if (StructReader.Open(_view, start, 20, "COFFファイルヘッダー") is not { } r) return null;
        ushort machine = r.U16("Machine", MachineName);
        ushort sections = r.U16("NumberOfSections");
        r.U32("TimeDateStamp", v =>
            $"日時なら {DateTimeOffset.FromUnixTimeSeconds((long)v):yyyy-MM-dd HH:mm:ss} UTC");
        r.U32("PointerToSymbolTable");
        r.U32("NumberOfSymbols");
        ushort optionalSize = r.U16("SizeOfOptionalHeader");
        ushort flags = r.U16("Characteristics", CoffFlags);
        return new CoffHeader(r.Node, machine, sections, start + 20, optionalSize, flags);
    }
}
