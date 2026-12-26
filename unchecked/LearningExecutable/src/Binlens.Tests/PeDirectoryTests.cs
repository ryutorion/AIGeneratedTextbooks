// 第11章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeDirectoryTests
{
    private static readonly byte[] Dll = SampleFiles.Read("pe/x64/mathlib.dll");
    private static readonly long CountOffset = new PeFile(Dll).Optional!.DirectoriesOffset - 4;

    [Fact]
    public void 個数が少なければその数だけ読む()
    {
        var file = new PeFile(SampleFiles.Patch(Dll, CountOffset, 2, 0, 0, 0));
        Assert.Equal(2, file.Directories!.Items.Count);
        Assert.NotNull(file.Directory(DirectoryKind.Import));
        Assert.Null(file.Directory(DirectoryKind.Debug)); // 3番目以降は「ない」
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 個数が多すぎればヘッダーに入る数で止めて診断を出す()
    {
        var file = new PeFile(SampleFiles.Patch(Dll, CountOffset, 0xFF, 0xFF, 0xFF, 0xFF));
        Assert.Equal(16, file.Directories!.Items.Count);
        Assert.Single(file.Diagnostics.Items);
    }
}
