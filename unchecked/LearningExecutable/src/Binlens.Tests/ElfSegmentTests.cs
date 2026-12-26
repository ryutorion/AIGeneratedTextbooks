// 第28章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfSegmentTests
{
    [Theory]
    [InlineData("elf/main")]
    [InlineData("elf/libadd-32.so")]
    [InlineData("elf/libadd-be.so")]
    public void 先頭のPT_LOADはELFヘッダーを含む(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        Assert.Equal(0, file.AddressToOffset(file.Segments!.Items.First(s => s.Type == ElfFile.PtLoad).Address));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void オブジェクトファイルにはセグメントがない() =>
        Assert.Null(new ElfFile(SampleFiles.Read("elf/lib.o")).Segments);
}
