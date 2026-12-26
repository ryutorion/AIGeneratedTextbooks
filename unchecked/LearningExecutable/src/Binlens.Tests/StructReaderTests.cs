// 第6章
using Binlens.Core;

namespace Binlens.Tests;

public class StructReaderTests
{
    [Fact]
    public void 値と一緒に位置とサイズが残る()
    {
        var view = new ByteView(new byte[] { 0, 0, 0x34, 0x12, 0x78, 0x56, 0, 0 }, Endian.Little, new Diagnostics());
        StructReader r = StructReader.Open(view, 2, 6, "例")!;
        Field<ushort> a = r.U16("a");
        Field<uint> b = r.U32("b");
        Assert.Equal((0x1234, 2L, 2), (a.Value, a.Offset, a.Size));
        Assert.Equal((0x5678u, 4L, 4), (b.Value, b.Offset, b.Size));
        Assert.Equal(["a", "b"], r.Node.Children.Select(n => n.Name));
    }

    [Fact]
    public void 一部分の窓でもファイル全体での位置を保つ()
    {
        var view = new ByteView(new byte[16], Endian.Little, new Diagnostics());
        ByteView part = view.Slice(8, 8, "後半")!;
        Assert.Equal(10, StructReader.Open(part, 2, 4, "例")!.U32("x").Offset);
    }

    [Fact]
    public void 構造体のサイズを超える読み取りは0と診断になる()
    {
        var view = new ByteView(new byte[16], Endian.Little, new Diagnostics());
        StructReader r = StructReader.Open(view, 0, 2, "例")!;
        Assert.Equal(0u, r.U32("大きすぎる").Value);
        Assert.NotEmpty(view.Diagnostics.Items);
    }
}
