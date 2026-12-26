// 第12章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeSectionTests
{
    private static readonly byte[] Dll = SampleFiles.Read("pe/x64/mathlib.dll");

    [Fact]
    public void セクションの個数はCOFFヘッダーと一致する()
    {
        var file = new PeFile(Dll);
        Assert.Equal(file.Coff!.SectionCount, file.Sections!.Items.Count);
        Assert.Contains(file.Sections.Items, s => s.Name == ".text");
    }

    [Fact]
    public void ファイルに収まらないセクションは診断になる()
    {
        long pointer = new PeFile(Dll).Sections!.Node.Offset + 20; // 最初のPointerToRawData
        var file = new PeFile(SampleFiles.Patch(Dll, pointer, 0, 0, 0, 0x7F));
        Assert.NotNull(file.Sections);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
