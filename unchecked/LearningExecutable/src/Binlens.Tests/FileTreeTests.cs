// 第48章
using Binlens.Core;
using Binlens.Core.Model;

namespace Binlens.Tests;

public class FileTreeTests
{
    [Fact]
    public void 位置からいちばん狭い項目を見つける()
    {
        var (root, _) = FileTree.Build(SampleFiles.Read("pe/x64/app.exe"));
        IReadOnlyList<Node> path = FileTree.PathTo(root, 0x3D);
        Assert.Equal("e_lfanew", path[^1].Name);
        Assert.Same(root, path[0]);
    }

    [Theory]
    [InlineData("elf/main")]
    [InlineData("macho/main")]
    public void どの形式でも木になる(string path)
    {
        var (root, diagnostics) = FileTree.Build(SampleFiles.Read(path));
        Assert.True(root.Children.Count > 5);
        Assert.Empty(diagnostics.Items);
    }
}
