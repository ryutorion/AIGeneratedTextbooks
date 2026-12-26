// 第47章
using Binlens.Core.Model;

namespace Binlens.Tests;

public class SummaryTests
{
    [Theory]
    [InlineData("pe/x64/app.exe", "Add", "mathlib.dll")]
    [InlineData("macho/main", "_add", "@rpath/libadd.dylib")]
    [InlineData("elf/main", "add", null)] // ELFには、提供元のライブラリの記録がない
    public void インポートの提供元(string path, string name, string? library)
    {
        BinarySummary s = Summarizer.Summarize(SampleFiles.Read(path))!;
        Assert.Equal(library, s.Imports.Single(i => i.Name == name).Library);
        Assert.Empty(s.Diagnostics.Items);
    }

    [Fact]
    public void 実行ファイルでない入力はnull() => Assert.Null(Summarizer.Summarize(new byte[] { 1, 2, 3 }));
}
