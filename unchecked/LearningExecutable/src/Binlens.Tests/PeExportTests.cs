// 第15章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeExportTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll")]
    [InlineData("pe/x86/mathlib.dll")]
    [InlineData("pe/arm64/mathlib.dll")]
    public void 名前と序数と転送(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        PeExportTable exports = file.Exports!;
        Assert.Equal("KERNEL32.Sleep", exports.Items.Single(e => e.Names.Contains("ForwardedSleep")).Forwarder);
        Assert.Null(exports.Items.Single(e => e.Names.Contains("Add")).Forwarder);
        Assert.Empty(exports.Items.Single(e => e.Ordinal == 10).Names); // NONAME
        Assert.Empty(file.Diagnostics.Items);
    }
}
