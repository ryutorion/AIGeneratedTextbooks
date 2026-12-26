// 第41章
using Binlens.Core;

namespace Binlens.Tests;

public class Leb128Tests
{
    private static ByteView View(byte[] data) => new(data, Endian.Little, new Diagnostics());

    [Theory]
    [InlineData(new byte[] { 0x02 }, 2UL)]
    [InlineData(new byte[] { 0xE5, 0x8E, 0x26 }, 624485UL)]
    [InlineData(new byte[] { 0x80, 0x00 }, 0UL)] // 遠回りな書き方も有効
    [InlineData(new byte[] { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01 }, ulong.MaxValue)]
    public void 符号なし(byte[] data, ulong expected)
    {
        long at = 0;
        Assert.Equal(expected, Leb128.ReadUnsigned(View(data), ref at, data.Length, "値"));
        Assert.Equal(data.Length, at);
    }

    [Theory]
    [InlineData(new byte[] { 0x3F }, 63L)]
    [InlineData(new byte[] { 0x7F }, -1L)]
    [InlineData(new byte[] { 0xC0, 0xBB, 0x78 }, -123456L)]
    [InlineData(new byte[] { 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x7F }, long.MinValue)]
    public void 符号つき(byte[] data, long expected)
    {
        long at = 0;
        Assert.Equal(expected, Leb128.ReadSigned(View(data), ref at, data.Length, "値"));
    }

    [Theory]
    [InlineData(new byte[] { 0x80, 0x80 })] // 終わらない
    [InlineData(new byte[] { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02 })] // 65ビット目
    public void 不正な値は診断になる(byte[] data)
    {
        long at = 0;
        ByteView view = View(data);
        Assert.Null(Leb128.ReadUnsigned(view, ref at, data.Length, "値"));
        Assert.NotEmpty(view.Diagnostics.Items);
    }
}
