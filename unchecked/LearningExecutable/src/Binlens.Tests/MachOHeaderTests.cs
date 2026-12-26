// 第37章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOHeaderTests
{
    private static readonly byte[] Main = SampleFiles.Read("macho/main");

    [Fact]
    public void ロードコマンドはちょうどsizeofcmdsで終わる()
    {
        MachOHeader h = new MachOFile(Main).Header!;
        LoadCommand last = h.Commands[^1];
        Assert.Equal(32 + BitConverter.ToUInt32(Main, 20), last.Offset + last.Size);
    }

    [Theory]
    [InlineData(0)] // 進まない
    [InlineData(4)]
    [InlineData(0x7FFFFFF8)]
    public void 不正なcmdsizeで止まる(int size)
    {
        var file = new MachOFile(SampleFiles.Patch(Main, 32 + 4, BitConverter.GetBytes(size)));
        Assert.Empty(file.Header!.Commands);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
