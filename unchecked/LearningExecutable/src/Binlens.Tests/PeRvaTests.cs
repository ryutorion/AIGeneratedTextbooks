// 第13章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeRvaTests
{
    private static readonly PeFile File = new(SampleFiles.Read("pe/x64/mathlib.dll"));

    [Fact]
    public void セクションの先頭はPointerToRawDataに対応する()
    {
        foreach (PeSection s in File.Sections!.Items)
            Assert.Equal(s.RawPointer, File.TryMapRva(s.VirtualAddress).Offset);
    }

    [Fact]
    public void ヘッダー領域のRVAはそのままファイルオフセットになる() =>
        Assert.Equal(0x3C, File.TryMapRva(0x3C).Offset);

    [Fact]
    public void メモリにしかない部分は変換できない()
    {
        PeSection data = File.Sections!.Items.First(s => s.VirtualSize > s.RawSize);
        var (offset, error) = File.TryMapRva(data.VirtualAddress + data.RawSize);
        Assert.Null(offset);
        Assert.Contains("0で埋まる", error);
    }

    [Fact]
    public void どこにも属さないRVA() => Assert.Null(File.TryMapRva(0xFFFFFFFF).Offset);
}
