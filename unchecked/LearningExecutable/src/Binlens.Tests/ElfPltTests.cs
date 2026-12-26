// 第35章
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfPltTests
{
    [Theory]
    [InlineData("elf/main", "起動時")]
    [InlineData("elf/main-lazy", "遅延束縛")]
    public void 束縛の時期とスタブ(string path, string expected)
    {
        Node plt = new ElfFile(SampleFiles.Read(path)).Plt!;
        Assert.Contains(expected, plt.Children[0].Value);
        Node slot = plt.Children.Single(n => n.Value.StartsWith("add"));
        Assert.Contains(slot.Children, n => n.Name == "呼び出しの入口");
    }
}
