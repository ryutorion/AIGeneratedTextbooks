// 第31章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfDynamicTests
{
    [Theory]
    [InlineData("elf/main")]
    [InlineData("elf/main-nosections")] // セクションがなくても同じ結果になる
    public void 依存ライブラリ(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        Assert.Contains("libc.so.6", file.Dynamic!.Needed);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 共有ライブラリは自分の名前を持つ() =>
        Assert.Equal("libadd.so", new ElfFile(SampleFiles.Read("elf/libadd.so")).Dynamic!.SoName);
}
