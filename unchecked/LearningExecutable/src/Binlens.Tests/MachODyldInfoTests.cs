// 第42章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachODyldInfoTests
{
    private static readonly byte[] Main = SampleFiles.Read("macho/main-old");

    [Fact]
    public void addへのバインドは通常と遅延の2か所()
    {
        var file = new MachOFile(Main);
        Assert.Equal(2, file.DyldInfo!.Fixups.Count(f => f.Symbol == "_add"));
        Assert.Contains(file.DyldInfo.Fixups, f => f.Symbol is null); // リベース
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 回数が巨大でもセグメントの外で止まる()
    {
        long at = new MachOFile(Main).DyldInfo!.Node.Children.Single(n => n.Name == "rebase").Offset;
        // SET_SEGMENT 3（__DATA）+0、DO_REBASE_ULEB_TIMES 約340億回
        var file = new MachOFile(SampleFiles.Patch(Main, at, 0x23, 0x00, 0x60, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F));
        Assert.NotNull(file.DyldInfo);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
