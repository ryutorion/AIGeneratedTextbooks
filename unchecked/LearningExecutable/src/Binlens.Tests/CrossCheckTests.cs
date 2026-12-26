// 第50章 既存の実装との差分テスト
using System.Reflection.PortableExecutable;
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class CrossCheckTests
{
    private static readonly string Runtime = Path.GetDirectoryName(typeof(object).Assembly.Location)!;

    public static TheoryData<string> Files => new(Directory.EnumerateFiles(Runtime, "*.dll")
        .Concat(Directory.EnumerateFiles(Path.Combine(SampleFiles.Root, "pe"), "*.*", SearchOption.AllDirectories)));

    [Theory]
    [MemberData(nameof(Files))]
    public void ヘッダーがPEReaderと一致する(string path)
    {
        byte[] data = File.ReadAllBytes(path);
        using var reader = new PEReader(new MemoryStream(data));
        PEHeaders expected = reader.PEHeaders;
        var actual = new PeFile(data);

        Assert.Equal((ushort)expected.CoffHeader.Machine, actual.Coff!.Machine);
        Assert.Equal(expected.IsDll, actual.Coff.IsDll);
        Assert.Equal(expected.PEHeader!.ImageBase, actual.Optional!.ImageBase);
        Assert.Equal((uint)expected.PEHeader.AddressOfEntryPoint, actual.Optional.EntryPoint);
        Assert.Equal(expected.PEHeader.CheckSum == 0 ? 0u : expected.PEHeader.CheckSum,
            BitConverter.ToUInt32(data, (int)actual.Optional.CheckSumOffset));
        Assert.Equal(
            expected.SectionHeaders.Select(s => (s.Name, (uint)s.VirtualSize, (uint)s.VirtualAddress,
                (uint)s.SizeOfRawData, (uint)s.PointerToRawData)),
            actual.Sections!.Items.Select(s => (s.Name, s.VirtualSize, s.VirtualAddress, s.RawSize, s.RawPointer)));
        Assert.Equal((uint)expected.PEHeader.ImportTableDirectory.RelativeVirtualAddress,
            actual.Directory(DirectoryKind.Import)?.Address ?? 0);
        Assert.Equal((uint?)expected.CorHeader?.EntryPointTokenOrRelativeVirtualAddress, actual.Cli?.EntryPointToken);
    }
}
