// 第3章
using Binlens.Core;

namespace Binlens.Tests;

public class HexDumpTests
{
    [Fact]
    public void 一行はオフセットと16進と文字でできている()
    {
        string line = HexDump.FormatLine(0x10, "MZ\x90"u8[..2]);
        Assert.StartsWith("00000010  4D 5A ", line);
        Assert.EndsWith("  MZ", line);
    }

    [Fact]
    public void 範囲外を指定しても落ちない()
    {
        Assert.Empty(HexDump.FormatLines([1, 2, 3], offset: 100, length: 16));
        Assert.Single(HexDump.FormatLines([1, 2, 3], offset: 0, length: 1000));
    }
}
