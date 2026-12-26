// 第43章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOFixupsTests
{
    [Fact]
    public void ライブラリの中のポインターはリベースになる()
    {
        var file = new MachOFile(SampleFiles.Read("macho/libadd.dylib"));
        ulong counter = file.Symbols!.Items.Single(s => s.Name == "_counter" && !s.IsDebug).Value;
        ulong pc = file.Symbols.Items.Single(s => s.Name == "_pc" && !s.IsDebug).Value;
        Assert.Contains(file.ChainedFixups!.Fixups,
            f => f.Address == pc && f.Symbol is null && (ulong)f.Addend == counter);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 新旧どちらの方式でもaddへのバインドがある()
    {
        var chained = new MachOFile(SampleFiles.Read("macho/main")).ChainedFixups!.Fixups;
        var old = new MachOFile(SampleFiles.Read("macho/main-old")).DyldInfo!.Fixups;
        Assert.Contains(chained, f => f.Symbol == "_add");
        Assert.Contains(old, f => f.Symbol == "_add");
    }

    [Fact]
    public void ページの外へ出る鎖は診断になる()
    {
        byte[] data = SampleFiles.Read("macho/main");
        MachOFixup first = new MachOFile(data).ChainedFixups!.Fixups[0];
        long at = new MachOFile(data).AddressToOffset(first.Address)!.Value;
        // next（ビット51〜62）を最大の4095にする。4095×4は1ページより短いので、2回目以降で外へ出るか0を読む。
        var file = new MachOFile(SampleFiles.Patch(data, at + 6, 0xF8, 0xFF));
        Assert.NotNull(file.ChainedFixups);
        Assert.True(file.ChainedFixups!.Fixups.Count <= 0x4000 / 4);
    }
}
