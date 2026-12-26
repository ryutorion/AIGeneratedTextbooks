// 第32章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfHashTests
{
    [Fact]
    public void ハッシュ関数の既知の値()
    {
        Assert.Equal(0x077905A6u, ElfFile.SysVHash("printf"));
        Assert.Equal(0x156B2BB8u, ElfFile.GnuHash("printf"));
    }

    [Theory]
    [InlineData("elf/libadd.so")] // SysVとGNUの両方がある
    [InlineData("elf/libadd-arm64.so")]
    [InlineData("elf/libadd-be.so")]
    [InlineData("elf/main-lazy")] // GNUの表に登録が1つもなく、個数を決められない
    public void ハッシュ表から求めた個数がセクションと一致する(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        ulong expected = file.Sections!.Items.Single(s => s.Type == ElfFile.ShtDynsym).Size / 24;
        Assert.Equal((int)expected, file.DynamicSymbols.Count);
    }

    [Theory]
    [InlineData("add", "一致")]
    [InlineData("addtwo", "一致")]
    [InlineData("nosuch", "ない")]
    public void 名前で探す(string name, string expected) =>
        Assert.Contains(expected, new ElfFile(SampleFiles.Read("elf/libadd.so")).Lookup(name).Last());
}
