// 第7章
using Binlens.Core;

namespace Binlens.Tests;

public class FileIdentifierTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll", FileKind.Pe)]
    [InlineData("elf/main", FileKind.Elf)]
    [InlineData("elf/libadd-be.so", FileKind.Elf)]
    [InlineData("macho/main", FileKind.MachO)]
    public void 実物のサンプル(string path, FileKind expected) =>
        Assert.Equal(expected, FileIdentifier.Identify(SampleFiles.Read(path)).Kind);

    [Fact]
    public void Javaのクラスファイルをユニバーサルと間違えない()
    {
        // CAFEBABE、minor 0、major 65（Java 21）
        byte[] java = [0xCA, 0xFE, 0xBA, 0xBE, 0, 0, 0, 65, .. new byte[64]];
        Assert.Equal(FileKind.JavaClass, FileIdentifier.Identify(java).Kind);
    }

    [Theory]
    [InlineData(new byte[0])]
    [InlineData(new byte[] { 0x4D, 0x5A })]
    [InlineData(new byte[] { 0xCA, 0xFE, 0xBA, 0xBE })]
    public void 短すぎるファイルでも落ちない(byte[] data) =>
        Assert.NotEqual(FileKind.Pe, FileIdentifier.Identify(data).Kind);
}
