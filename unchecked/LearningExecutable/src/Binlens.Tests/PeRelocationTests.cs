// 第16章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeRelocationTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll", 10)]
    [InlineData("pe/x86/mathlib.dll", 3)]
    public void 書き換え先はどこかのセクションに入っている(string path, int type)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.NotEmpty(file.Relocations!.Items);
        Assert.All(file.Relocations.Items, r => Assert.Equal(type, r.Type));
        Assert.All(file.Relocations.Items, r => Assert.NotNull(file.SectionOf(r.Rva)));
    }

    [Theory]
    [InlineData(0)] // 進まないので、検査がないと無限ループになる
    [InlineData(0xFFFFFFF0)]
    public void 不正なBlockSizeで止まる(uint size)
    {
        byte[] data = SampleFiles.Read("pe/x64/mathlib.dll");
        long at = new PeFile(data).Relocations!.Node.Offset + 4;
        var file = new PeFile(SampleFiles.Patch(data, at, BitConverter.GetBytes(size)));
        Assert.Empty(file.Relocations!.Items);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
