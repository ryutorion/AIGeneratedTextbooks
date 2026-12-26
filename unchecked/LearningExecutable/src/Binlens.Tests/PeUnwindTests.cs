// 第19章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeUnwindTests
{
    [Fact]
    public void すべての関数にアンワインド情報が付く()
    {
        var file = new PeFile(SampleFiles.Read("pe/x64/mathlib.dll"));
        Assert.All(file.Unwind!.Children.Where(n => n.Name == "UnwindInfoAddress"),
            n => Assert.Single(n.Children));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void x86には関数表がない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/x86/mathlib.dll")).Unwind);
}
