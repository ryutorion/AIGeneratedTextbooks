// 第39章
using System.Buffers.Binary;
using Binlens.Core;
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class UniversalTests
{
    /// <summary>中身を4096バイト境界に並べた、Universal Binaryを組み立てる。</summary>
    public static byte[] Build(params (uint Cpu, uint Subtype, byte[] Content)[] items)
    {
        const int alignment = 0x1000;
        var header = new byte[8 + items.Length * 20];
        void Put(int at, uint value) => BinaryPrimitives.WriteUInt32BigEndian(header.AsSpan(at), value);
        Put(0, 0xCAFEBABE);
        Put(4, (uint)items.Length);
        var output = new MemoryStream();
        int next = alignment;
        for (int i = 0; i < items.Length; i++)
        {
            var (cpu, subtype, content) = items[i];
            uint[] fields = [cpu, subtype, (uint)next, (uint)content.Length, 12];
            for (int f = 0; f < 5; f++) Put(8 + i * 20 + f * 4, fields[f]);
            output.Position = next;
            output.Write(content);
            next = (next + content.Length + alignment - 1) / alignment * alignment;
        }
        output.Position = 0;
        output.Write(header);
        return output.ToArray();
    }

    private static readonly byte[] Library = SampleFiles.Read("macho/libadd.dylib");

    [Fact]
    public void 中身の位置はファイル全体で数える()
    {
        byte[] data = Build((0x0100000C, 0, Library));
        Assert.Equal(FileKind.Universal, FileIdentifier.Identify(data).Kind);
        var inner = new MachOFile(Assert.Single(new UniversalFile(data).Slices).View);
        Assert.Equal(0x1000, inner.Header!.Node.Offset);
    }

    [Fact]
    public void 複数の項目を区別する()
    {
        // 中身は同じで、2つ目の目録だけをarm64e（サブタイプ2）と書いたもの。
        var file = new UniversalFile(Build((0x0100000C, 0, Library), (0x0100000C, 2, Library)));
        Assert.Equal([0u, 2u], file.Slices.Select(s => s.CpuSubtype));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void ヘッダーと重なる中身は診断になる()
    {
        byte[] data = SampleFiles.Patch(Build((0x0100000C, 0, Library)), 16, 0, 0, 0, 0);
        var file = new UniversalFile(data);
        Assert.Empty(file.Slices);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
