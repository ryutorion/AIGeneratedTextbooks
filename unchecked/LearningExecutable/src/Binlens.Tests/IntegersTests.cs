// 第4章
using Binlens.Core;

namespace Binlens.Tests;

public class IntegersTests
{
    [Theory]
    [InlineData(Endian.Little, 0x00000140UL)]
    [InlineData(Endian.Big, 0x40010000UL)]
    public void 同じバイト列でも読み方で値が変わる(Endian endian, ulong expected) =>
        Assert.Equal(expected, Integers.Read([0x40, 0x01, 0x00, 0x00], endian));

    [Fact]
    public void 一バイトならエンディアンは関係ない() =>
        Assert.Equal(Integers.Read([0x7F], Endian.Little), Integers.Read([0x7F], Endian.Big));
}
