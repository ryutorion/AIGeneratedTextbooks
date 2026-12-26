// 第22章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeLoadConfigTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll")]
    [InlineData("pe/x86/mathlib.dll")]
    public void 制御フローガードの表がある(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.NotEqual(0u, file.LoadConfig!["GuardCFFunctionCount"]);
        Assert.Contains(file.LoadConfig.Node.Children, n => n.Name == "CFG関数表");
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 古い版の短い構造体も読める()
    {
        byte[] data = SampleFiles.Read("pe/x64/mathlib.dll");
        long at = new PeFile(data).LoadConfig!.Node.Offset;
        var file = new PeFile(SampleFiles.Patch(data, at, 0x70, 0, 0, 0)); // SEHandlerCountまで
        Assert.NotEqual(0u, file.LoadConfig!["SecurityCookie"]);
        Assert.Equal(0u, file.LoadConfig["GuardFlags"]);
        Assert.Empty(file.Diagnostics.Items);
    }
}
