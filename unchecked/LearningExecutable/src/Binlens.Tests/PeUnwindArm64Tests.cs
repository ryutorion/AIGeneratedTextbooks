// 第20章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeUnwindArm64Tests
{
    [Fact]
    public void 圧縮形式とxdata形式の両方が現れる()
    {
        var file = new PeFile(SampleFiles.Read("pe/arm64/mathlib.dll"));
        var data = file.Unwind!.Children.Where(n => n.Name == "UnwindData").ToList();
        Assert.Contains(data, n => n.Value.Contains("圧縮形式"));
        Assert.Contains(data, n => n.Children.Count == 1);
        Assert.Empty(file.Diagnostics.Items);
    }
}
