// 第33章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfVersionTests
{
    [Fact]
    public void 提供する側と求める側で同じ版の名前が現れる()
    {
        var library = new ElfFile(SampleFiles.Read("elf/libadd.so"));
        var main = new ElfFile(SampleFiles.Read("elf/main"));
        Assert.Contains("LIBADD_1.1", library.Versions!.Names.Values);
        Assert.Contains("LIBADD_1.0", main.Versions!.Names.Values);
        Assert.Contains(main.Versions.Node.Descendants(), n => n.Value.EndsWith(" add@LIBADD_1.0"));
        Assert.Contains(library.Versions.Node.Descendants(), n => n.Value.EndsWith(" addtwo@@LIBADD_1.1"));
    }

    [Fact]
    public void 版を使わないファイルもある() =>
        Assert.Null(new ElfFile(SampleFiles.Read("elf/libadd-be.so")).Versions);
}
