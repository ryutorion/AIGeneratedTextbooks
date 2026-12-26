// 第30章
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfSymbolTests
{
    [Theory]
    [InlineData("elf/lib.o")]
    [InlineData("elf/lib-32.o")]
    [InlineData("elf/lib-be.o")]
    public void 定義された関数が見つかる(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        Node table = Assert.Single(file.SymbolTables!.Children);
        Assert.Contains(table.Children, n => n.Value.StartsWith("定義") && n.Value.EndsWith(" addtwo"));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 共有ライブラリには2つの表がある()
    {
        var file = new ElfFile(SampleFiles.Read("elf/libadd.so"));
        Assert.Equal([".dynsym", ".symtab"], file.SymbolTables!.Children.Select(n => n.Name));
    }
}
