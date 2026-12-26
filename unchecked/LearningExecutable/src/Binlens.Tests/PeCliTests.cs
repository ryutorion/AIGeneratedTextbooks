// 第24章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeCliTests
{
    [Fact]
    public void マネージドDLLには5種類のストリームがある()
    {
        var file = new PeFile(File.ReadAllBytes(typeof(PeFile).Assembly.Location));
        string[] names = [.. file.Cli!.Streams.Select(s => s.Name)];
        Assert.Contains("#~", names);
        Assert.Contains("#Strings", names);
        Assert.Contains("#Blob", names);
        Assert.StartsWith("v4.0", file.Cli.RuntimeVersion);
    }

    [Fact]
    public void ネイティブのDLLにはCLIヘッダーがない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/x64/mathlib.dll")).Cli);
}
