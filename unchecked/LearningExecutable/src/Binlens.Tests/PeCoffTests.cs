// 第9章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeCoffTests
{
    [Theory]
    [InlineData("pe/x64/app.exe", PeFile.MachineX64, false)]
    [InlineData("pe/x64/mathlib.dll", PeFile.MachineX64, true)]
    [InlineData("pe/x86/mathlib.dll", PeFile.MachineX86, true)]
    [InlineData("pe/arm64/app.exe", PeFile.MachineArm64, false)]
    public void CPUと種別(string path, ushort machine, bool isDll)
    {
        CoffHeader coff = new PeFile(SampleFiles.Read(path)).Coff!;
        Assert.Equal((machine, isDll), (coff.Machine, coff.IsDll));
    }

    [Fact]
    public void DLLかどうかはファイル名ではなくフラグで決まる()
    {
        byte[] dll = SampleFiles.Read("pe/x64/mathlib.dll");
        long flags = new PeFile(dll).Coff!.Node.Children[^1].Offset;
        byte high = (byte)(dll[flags + 1] & ~0x20); // 0x2000（DLL）を消す
        Assert.False(new PeFile(SampleFiles.Patch(dll, flags + 1, high)).Coff!.IsDll);
    }
}
