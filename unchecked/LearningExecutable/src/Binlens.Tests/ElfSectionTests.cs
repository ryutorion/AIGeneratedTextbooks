// 第29章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfSectionTests
{
    [Fact]
    public void セクションの目録を消してもセグメントは読める()
    {
        var file = new ElfFile(SampleFiles.Read("elf/main-nosections"));
        Assert.Null(file.Sections);
        Assert.NotEmpty(file.Segments!.Items);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 個数と名前表の番号が16ビットに収まらない場合の拡張表現()
    {
        byte[] data = SampleFiles.Read("elf/main");
        var normal = new ElfFile(data);
        long zero = (long)normal.Header!.SectionTable;
        // 本来の値を0番のセクションのsh_size（+32）とsh_link（+40）へ移し、ヘッダー側を目印に変える。
        data = SampleFiles.Patch(data, zero + 32, BitConverter.GetBytes((ulong)normal.Header.SectionCount));
        data = SampleFiles.Patch(data, zero + 40, BitConverter.GetBytes((uint)normal.Header.SectionNameIndex));
        data = SampleFiles.Patch(data, 60, 0, 0, 0xFF, 0xFF); // e_shnum = 0, e_shstrndx = SHN_XINDEX
        var extended = new ElfFile(data);
        Assert.Equal(normal.Sections!.Items.Select(s => s.Name), extended.Sections!.Items.Select(s => s.Name));
        Assert.Empty(extended.Diagnostics.Items);
    }

    [Fact]
    public void セグメントの個数の拡張表現()
    {
        byte[] data = SampleFiles.Read("elf/main");
        var normal = new ElfFile(data);
        data = SampleFiles.Patch(data, (long)normal.Header!.SectionTable + 44, // 0番のsh_info
            BitConverter.GetBytes((uint)normal.Header.SegmentCount));
        data = SampleFiles.Patch(data, 56, 0xFF, 0xFF); // e_phnum = PN_XNUM
        Assert.Equal(normal.Segments!.Items, new ElfFile(data).Segments!.Items);
    }
}
