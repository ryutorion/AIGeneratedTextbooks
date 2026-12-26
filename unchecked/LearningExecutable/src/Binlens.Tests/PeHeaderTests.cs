// 第8章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeHeaderTests
{
    private static readonly byte[] Dll = SampleFiles.Read("pe/x64/mathlib.dll");

    [Fact]
    public void 正常なファイルに診断は出ない()
    {
        var file = new PeFile(Dll);
        Assert.NotNull(file.Dos);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 範囲外を指すe_lfanewは診断になる()
    {
        var file = new PeFile(SampleFiles.Patch(Dll, 0x3C, 0xF0, 0xFF, 0xFF, 0xFF));
        Assert.Null(file.Dos);
        Assert.NotEmpty(file.Diagnostics.Items);
    }

    [Fact]
    public void Richヘッダーがなくても問題ではない()
    {
        var file = new PeFile(File.ReadAllBytes(typeof(PeFile).Assembly.Location));
        Assert.Null(file.Rich);
        Assert.Empty(file.Diagnostics.Items);
    }
}
