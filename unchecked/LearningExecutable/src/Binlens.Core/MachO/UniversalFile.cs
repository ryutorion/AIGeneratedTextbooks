// 第39章 Universal Binary
namespace Binlens.Core.MachO;

public sealed record UniversalSlice(uint CpuType, uint CpuSubtype, ByteView View);

public sealed class UniversalFile
{
    public Diagnostics Diagnostics { get; } = new();
    public Node? Node { get; }
    public IReadOnlyList<UniversalSlice> Slices { get; } = [];

    public UniversalFile(ReadOnlyMemory<byte> data)
    {
        // 中身のエンディアンに関係なく、外側のヘッダーは常にビッグエンディアン。
        var view = new ByteView(data, Endian.Big, Diagnostics);
        if (view.ReadUInt(0, 4, "magic") is not { } magic) return;
        if (magic is not (0xCAFEBABE or 0xCAFEBABF))
        {
            view.Report(0, "magic", "Universal Binaryではありません");
            return;
        }
        bool is64 = magic == 0xCAFEBABF;
        if (view.ReadUInt(4, 4, "nfat_arch") is not { } count) return;
        int entry = is64 ? 32 : 20;
        if (StructReader.Open(view, 0, 8 + ByteView.TableSize(count, entry), "Universalヘッダー") is not { } r) return;
        r.U32("magic", _ => is64 ? "FAT_MAGIC_64" : "FAT_MAGIC");
        r.U32("nfat_arch");
        Node = r.Node;
        var slices = new List<UniversalSlice>();
        for (ulong i = 0; i < count; i++)
        {
            uint cpu = r.U32($"[{i}] cputype", MachOFile.CpuName);
            uint subtype = r.U32("cpusubtype");
            ulong offset = r.Native("offset", is64, _ => "（ファイルオフセット）");
            ulong size = r.Native("size", is64);
            r.U32("align", v => $"（2の{v}乗）");
            if (is64) r.U32("reserved");
            long at = ByteView.ToOffset(offset), length = ByteView.ToOffset(size);
            if (at >= 0 && at < r.Node.Length) view.Report(at, $"[{i}]", "中身がヘッダーと重なっています");
            else if (view.Slice(at, length, $"[{i}]の中身") is { } slice)
                slices.Add(new UniversalSlice(cpu, subtype, slice));
        }
        Slices = slices;
    }
}
