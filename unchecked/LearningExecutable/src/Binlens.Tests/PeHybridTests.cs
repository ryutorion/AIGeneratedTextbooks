// 第26章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeHybridTests
{
    [Theory]
    [InlineData("pe/arm64ec/mathlib.dll", PeFile.MachineX64, "Arm64EC")]
    [InlineData("pe/arm64x/mathlib.dll", PeFile.MachineArm64, "Arm64X")]
    public void MachineだけではわからないハイブリッドPE(string path, ushort machine, string kind)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.Equal(machine, file.Coff!.Machine);
        Assert.StartsWith(kind, file.Hybrid!.Value);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 普通のArm64はハイブリッドではない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/arm64/mathlib.dll")).Hybrid);

    [Fact]
    public void Arm64Xの動的再配置はMachineをx64に書き換える()
    {
        var file = new PeFile(SampleFiles.Read("pe/arm64x/mathlib.dll"));
        var nodes = file.Hybrid!.Descendants().ToList();
        int first = nodes.FindIndex(n => n.Name == "書き換え");
        Assert.Contains($"RVA 0x{file.Coff!.Node.Offset:X} ", nodes[first].Value);
        Assert.StartsWith("0x8664", nodes[first + 1].Value);
    }
}
