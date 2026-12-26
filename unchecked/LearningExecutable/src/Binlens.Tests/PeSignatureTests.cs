// 第23章
using Binlens.Core;
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeSignatureTests
{
    // 公式配布の.NETランタイムに含まれる、署名つきのDLL。
    private static readonly byte[] Signed =
        File.ReadAllBytes(Path.Combine(Path.GetDirectoryName(typeof(object).Assembly.Location)!, "coreclr.dll"));

    private static string Verdict(byte[] data) =>
        new PeFile(data).Signature!.Descendants().Single(n => n.Name == "照合").Value;

    [Fact]
    public void 計算したハッシュが署名と一致する() => Assert.Equal("一致", Verdict(Signed));

    [Fact]
    public void 本体を1バイト変えると一致しない()
    {
        PeSection text = new PeFile(Signed).Sections!.Items[0];
        byte[] changed = SampleFiles.Patch(Signed, text.RawPointer, (byte)(Signed[text.RawPointer] ^ 1));
        Assert.StartsWith("不一致", Verdict(changed));
    }

    [Fact]
    public void CheckSumは変えても一致する()
    {
        long at = new PeFile(Signed).Optional!.CheckSumOffset;
        Assert.Equal("一致", Verdict(SampleFiles.Patch(Signed, at, 1, 2, 3, 4)));
    }

    [Fact]
    public void 長すぎるDERの長さは診断になる()
    {
        var view = new ByteView(new byte[] { 0x30, 0x84, 0xFF, 0xFF, 0xFF, 0xFF, 0 }, Endian.Little, new Diagnostics());
        Assert.Null(DerItem.Read(view, 0, view.Length));
        Assert.NotEmpty(view.Diagnostics.Items);
    }
}
