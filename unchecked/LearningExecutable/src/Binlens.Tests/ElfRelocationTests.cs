// 第34章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfRelocationTests
{
    [Theory]
    [InlineData("elf/main")]
    [InlineData("elf/main-arm64")]
    public void addへの参照が動的再配置にある(string path) =>
        Assert.Contains(new ElfFile(SampleFiles.Read(path)).Relocations!.Items,
            r => r.Table == "DT_JMPREL" && r.Name.StartsWith("add"));

    [Fact]
    public void RELRを展開すると普通の相対再配置と同じ数になる()
    {
        var file = new ElfFile(SampleFiles.Read("elf/libadd-relr.so"));
        Assert.Equal(3, file.Relocations!.Items.Count(r => r.Table == "DT_RELR"));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Theory]
    [InlineData("elf/lib.o")]
    [InlineData("elf/lib-be.o")]
    [InlineData("elf/lib-32.o")]
    public void オブジェクトファイルの再配置(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        Assert.Contains(file.Relocations!.Items, r => r.Name is "add" or "pc" or "counter");
        Assert.Empty(file.Diagnostics.Items);
    }
}
