// 第44章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOExportTests
{
    [Theory]
    [InlineData("macho/libadd.dylib")]
    [InlineData("macho/libadd-old.dylib")]
    public void 新旧どちらの方式でも同じ名前が得られる(string path)
    {
        var file = new MachOFile(SampleFiles.Read(path));
        Assert.Equal(["_add", "_addtwo", "_counter", "_pc"], file.Exports!.Items.Select(e => e.Name).Order());
        foreach (MachOExport e in file.Exports.Items)
            Assert.Equal(e.Address, file.Symbols!.Items.Single(s => s.Name == e.Name && !s.IsDebug).Value);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 根へ戻る枝があっても止まる()
    {
        byte[] data = SampleFiles.Read("macho/libadd.dylib");
        long root = new MachOFile(data).Exports!.Node.Offset;
        // 根は「終端0、子1つ、"_"、子の位置」の5バイト。位置を0（根）にする。
        var file = new MachOFile(SampleFiles.Patch(data, root + 4, 0));
        Assert.Empty(file.Exports!.Items);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
