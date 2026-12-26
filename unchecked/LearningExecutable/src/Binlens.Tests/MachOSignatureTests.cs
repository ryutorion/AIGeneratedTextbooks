// 第45章
using Binlens.Core;
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOSignatureTests
{
    private static readonly byte[] Library = SampleFiles.Read("macho/libadd.dylib");

    private static Node Pages(byte[] data) =>
        new MachOFile(data).CodeSignature!.Descendants().Single(n => n.Name == "ページのハッシュ");

    [Fact]
    public void すべてのページが一致する() =>
        Assert.All(Pages(Library).Children, n => Assert.EndsWith(" 一致", n.Value));

    [Fact]
    public void 書き換えたページだけが一致しなくなる()
    {
        Node pages = Pages(SampleFiles.Patch(Library, 0x1234, 0xFF));
        Node bad = Assert.Single(pages.Children, n => n.Value.EndsWith("不一致"));
        Assert.Equal("ページ1", bad.Name); // 0x1234は2番目の4096バイト
    }
}
