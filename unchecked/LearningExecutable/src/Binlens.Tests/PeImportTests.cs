// 第14章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeImportTests
{
    [Theory]
    [InlineData("pe/x64/app.exe")]
    [InlineData("pe/x86/app.exe")]
    [InlineData("pe/arm64/app.exe")]
    public void 自作DLLのAddをインポートしている(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        PeImportedDll dll = file.Imports!.Dlls.Single(d => d.Name == "mathlib.dll");
        Assert.Equal("Add", Assert.Single(dll.Functions).Name);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 名前のRVAが不正でも残りのDLLを読む()
    {
        byte[] data = SampleFiles.Read("pe/x64/app.exe");
        var good = new PeFile(data).Imports!;
        var bad = new PeFile(SampleFiles.Patch(data, good.Node.Offset + 12, 0xFF, 0xFF, 0xFF, 0x7F));
        Assert.Equal(good.Dlls.Count, bad.Imports!.Dlls.Count);
        Assert.NotEmpty(bad.Diagnostics.Items);
    }
}
