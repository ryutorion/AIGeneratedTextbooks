// 第36章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfKindTests
{
    [Theory]
    [InlineData("elf/main", "位置独立実行ファイル（PIE）", false)]
    [InlineData("elf/main-lazy", "位置固定の実行ファイル", false)]
    [InlineData("elf/libadd.so", "共有ライブラリ", true)]
    [InlineData("elf/lib.o", "再配置可能ファイル（.o）", false)]
    public void 種別(string path, string description, bool isLibrary)
    {
        ElfKind kind = new ElfFile(SampleFiles.Read(path)).Kind;
        Assert.Equal((description, isLibrary), (kind.Description, kind.IsLibrary));
    }
}
