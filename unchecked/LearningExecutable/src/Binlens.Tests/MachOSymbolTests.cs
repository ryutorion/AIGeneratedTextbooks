// 第40章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOSymbolTests
{
    [Fact]
    public void 未定義シンボルは提供元のライブラリを番号で示す()
    {
        var file = new MachOFile(SampleFiles.Read("macho/main"));
        MachOSymbol add = file.Symbols!.Items.Single(s => s.IsUndefined && s.Name == "_add");
        Assert.Equal("@rpath/libadd.dylib", file.Dylibs.Names[add.LibraryOrdinal - 1]);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void ライブラリは自分の名前を持つ() =>
        Assert.Equal("@rpath/libadd.dylib", new MachOFile(SampleFiles.Read("macho/libadd.dylib")).Dylibs.OwnName);
}
