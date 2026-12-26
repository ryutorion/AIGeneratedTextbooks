// 第10章 オプショナルヘッダー（データディレクトリの手前まで）
namespace Binlens.Core.Pe;

public sealed record OptionalHeader(Node Node, bool Is64, uint EntryPoint, ulong ImageBase,
    uint SectionAlignment, uint FileAlignment, uint SizeOfImage, uint SizeOfHeaders,
    long CheckSumOffset, uint DirectoryCount, long DirectoriesOffset);

public sealed partial class PeFile
{
    private static readonly Func<ulong, string> SubsystemName = Names.Of(
        (1, "NATIVE"), (2, "WINDOWS_GUI"), (3, "WINDOWS_CUI"), (10, "EFI_APPLICATION"));

    private static readonly Func<ulong, string> DllFlags = Names.Flags(
        (0x0020, "HIGH_ENTROPY_VA"), (0x0040, "DYNAMIC_BASE"), (0x0080, "FORCE_INTEGRITY"),
        (0x0100, "NX_COMPAT"), (0x0200, "NO_ISOLATION"), (0x0400, "NO_SEH"), (0x0800, "NO_BIND"),
        (0x1000, "APPCONTAINER"), (0x4000, "GUARD_CF"), (0x8000, "TERMINAL_SERVER_AWARE"));

    public OptionalHeader? Optional => field ??= ReadOptional();

    private OptionalHeader? ReadOptional()
    {
        if (Coff is null) return null;
        long start = Coff.OptionalOffset;
        if (_view.ReadUInt(start, 2, "オプショナルヘッダーのMagic") is not { } magic) return null;
        if (magic is not (0x10B or 0x20B))
        {
            _view.Report(start, "Magic", $"0x{magic:X}はPE32（0x10B）でもPE32+（0x20B）でもありません");
            return null;
        }
        bool is64 = magic == 0x20B;
        int fixedSize = is64 ? 112 : 96;
        if (Coff.OptionalSize < fixedSize)
        {
            _view.Report(start, "SizeOfOptionalHeader", $"固定部分の{fixedSize}バイトより小さい値です");
            return null;
        }
        if (StructReader.Open(_view, start, fixedSize, "オプショナルヘッダー") is not { } r) return null;
        r.U16("Magic", v => v == 0x20B ? "PE32+" : "PE32");
        r.U8("MajorLinkerVersion");
        r.U8("MinorLinkerVersion");
        r.U32("SizeOfCode");
        r.U32("SizeOfInitializedData");
        r.U32("SizeOfUninitializedData");
        uint entry = r.U32("AddressOfEntryPoint", _ => "（RVA）");
        r.U32("BaseOfCode", _ => "（RVA）");
        if (!is64) r.U32("BaseOfData", _ => "（RVA）"); // PE32+にはない
        ulong imageBase = r.Native("ImageBase", is64, _ => "（VA）");
        uint sectionAlignment = r.U32("SectionAlignment");
        uint fileAlignment = r.U32("FileAlignment");
        r.U16("MajorOperatingSystemVersion");
        r.U16("MinorOperatingSystemVersion");
        r.U16("MajorImageVersion");
        r.U16("MinorImageVersion");
        r.U16("MajorSubsystemVersion");
        r.U16("MinorSubsystemVersion");
        r.U32("Win32VersionValue");
        uint sizeOfImage = r.U32("SizeOfImage");
        uint sizeOfHeaders = r.U32("SizeOfHeaders");
        Field<uint> checkSum = r.U32("CheckSum");
        r.U16("Subsystem", SubsystemName);
        r.U16("DllCharacteristics", DllFlags);
        r.Native("SizeOfStackReserve", is64);
        r.Native("SizeOfStackCommit", is64);
        r.Native("SizeOfHeapReserve", is64);
        r.Native("SizeOfHeapCommit", is64);
        r.U32("LoaderFlags");
        uint count = r.U32("NumberOfRvaAndSizes");
        return new OptionalHeader(r.Node, is64, entry, imageBase, sectionAlignment, fileAlignment,
            sizeOfImage, sizeOfHeaders, checkSum.Offset, count, start + fixedSize);
    }
}
