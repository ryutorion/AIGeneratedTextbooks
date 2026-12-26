// 第18章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeTlsTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll")]
    [InlineData("pe/x86/mathlib.dll")]
    public void コールバックが1つ以上ある(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.Contains(file.Tls!.Children, n => n.Name.StartsWith("コールバック"));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void ImageBaseより小さいVAは変換できない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/x64/mathlib.dll")).VaToRva(0x1000));
}
