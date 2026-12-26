// 第21章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeDebugTests
{
    [Fact]
    public void 再現可能ビルドの印を見分ける()
    {
        Assert.True(new PeFile(SampleFiles.Read("pe/x64/mathlib.dll")).Debug!.Reproducible); // /Brepro
        Assert.False(new PeFile(SampleFiles.Read("pe/x64/app.exe")).Debug!.Reproducible);
    }

    [Fact]
    public void PDBの識別子とファイル名()
    {
        PeDebugInfo debug = new PeFile(SampleFiles.Read("pe/x64/app.exe")).Debug!;
        Assert.NotNull(debug.PdbId);
        Assert.Equal("app.pdb", debug.PdbPath);
    }
}
