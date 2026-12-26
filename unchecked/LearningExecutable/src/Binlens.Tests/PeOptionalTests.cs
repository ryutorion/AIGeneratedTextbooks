// 第10章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeOptionalTests
{
    [Theory]
    [InlineData("pe/x64/app.exe", true, 112)]
    [InlineData("pe/x86/app.exe", false, 96)]
    public void PE32とPE32プラスで固定部分の長さが違う(string path, bool is64, int size)
    {
        OptionalHeader header = new PeFile(SampleFiles.Read(path)).Optional!;
        Assert.Equal((is64, size), (header.Is64, (int)header.Node.Length));
        Assert.Equal(16u, header.DirectoryCount);
    }

    [Fact]
    public void 未知のMagicは診断になる()
    {
        byte[] data = SampleFiles.Read("pe/x64/app.exe");
        long magic = new PeFile(data).Coff!.OptionalOffset;
        var file = new PeFile(SampleFiles.Patch(data, magic, 0x07, 0x01));
        Assert.Null(file.Optional);
        Assert.Single(file.Diagnostics.Items);
    }
}
