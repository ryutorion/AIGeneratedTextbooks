// 第38章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOSegmentTests
{
    [Fact]
    public void セグメントの中にセクションが入っている()
    {
        var file = new MachOFile(SampleFiles.Read("macho/main"));
        MachOSegment text = file.Segments!.Items.Single(s => s.Name == "__TEXT");
        Assert.Contains(text.Sections, s => s.Name == "__text");
        Assert.All(text.Sections, s => Assert.InRange(s.Address, text.Address, text.Address + text.MemorySize));
        Assert.Equal(text.Address, file.BaseAddress);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void オブジェクトファイルのセグメントは名前がない1つだけ()
    {
        MachOSegment only = Assert.Single(new MachOFile(SampleFiles.Read("macho/lib.o")).Segments!.Items);
        Assert.Equal("", only.Name);
        Assert.Contains(only.Sections, s => (s.Segment, s.Name) == ("__TEXT", "__text"));
    }
}
