// 第17章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeResourceTests
{
    private static readonly byte[] Exe = SampleFiles.Read("pe/x64/app.exe");

    [Fact]
    public void バージョン情報が見つかる()
    {
        var file = new PeFile(Exe);
        Assert.Contains(file.Resources!.Children, n => n.Value.Contains("VERSION"));
        Assert.Single(file.Resources.Descendants(), n => n.Name == "中身");
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 自分自身を指すディレクトリで止まる()
    {
        // 最初の項目のOffsetToDataを「次の階層は先頭（0）」に書き換える。
        long at = new PeFile(Exe).Resources!.Offset + 16 + 4;
        var file = new PeFile(SampleFiles.Patch(Exe, at, 0, 0, 0, 0x80));
        Assert.NotNull(file.Resources);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
