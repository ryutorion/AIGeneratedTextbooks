// 第5章
using Binlens.Core;

namespace Binlens.Tests;

public class ByteViewTests
{
    private static ByteView View(params byte[] data) => new(data, Endian.Little, new Diagnostics());

    [Theory]
    [InlineData(0, 4, true)]
    [InlineData(4, 0, true)] // 末尾ちょうどの空の範囲は正しい
    [InlineData(1, 4, false)]
    [InlineData(-1, 1, false)]
    [InlineData(1, long.MaxValue, false)] // 足し算で確かめると桁あふれする
    [InlineData(long.MaxValue, long.MaxValue, false)]
    public void 範囲の判定(long offset, long length, bool expected) =>
        Assert.Equal(expected, View(1, 2, 3, 4).Contains(offset, length));

    [Fact]
    public void 範囲外は例外ではなく診断になる()
    {
        ByteView view = View(1, 2);
        Assert.Null(view.ReadUInt(1, 4, "テスト"));
        Diagnostic d = Assert.Single(view.Diagnostics.Items);
        Assert.Equal((1, "テスト"), (d.Offset, d.Where));
    }

    [Fact]
    public void 個数とサイズの掛け算があふれたら範囲外になる()
    {
        Assert.Equal(-1, ByteView.TableSize(ulong.MaxValue, 40));
        Assert.Equal(-1, ByteView.ToOffset(ulong.MaxValue));
    }

    [Fact]
    public void 終端のない文字列は診断になる()
    {
        ByteView view = View((byte)'a', (byte)'b');
        Assert.Null(view.ReadCString(0, "名前"));
        Assert.Single(view.Diagnostics.Items);
    }
}
