// 第25章 メタデータの表
namespace Binlens.Core.Pe;

public sealed record PeMetadata(Node Node, uint[] RowCounts, string? AssemblyName,
    IReadOnlyList<string> TypeNames, IReadOnlyList<string> References);

public sealed partial class PeFile
{
    public PeMetadata? Metadata => field ??= ReadMetadata();

    private PeMetadata? ReadMetadata()
    {
        if (Cli?.Streams.FirstOrDefault(s => s.Name == "#~") is not { } stream) return null;
        if (_view.Slice(stream.Offset, stream.Size, "#~") is not { } area) return null;
        if (area.ReadUInt(8, 8, "Valid") is not { } valid) return null;
        int present = System.Numerics.BitOperations.PopCount(valid);
        if (StructReader.Open(area, 0, 24 + present * 4L, "#~ストリーム") is not { } r) return null;
        r.U32("Reserved");
        r.U8("MajorVersion");
        r.U8("MinorVersion");
        byte heapSizes = r.U8("HeapSizes");
        r.U8("Reserved");
        r.U64("Valid", _ => $"表が{present}個");
        r.U64("Sorted");
        var rows = new uint[64];
        for (int i = 0; i < 64; i++)
            if ((valid >> i & 1) != 0)
                rows[i] = r.U32(i < MetadataSchema.Tables.Length ? $"行数 {MetadataSchema.Tables[i].Name}" : $"行数 0x{i:X2}");

        string? assembly = null;
        var types = new List<string>();
        var references = new List<string>();
        long at = r.Node.Length;
        for (int table = 0; table < MetadataSchema.Tables.Length; table++)
        {
            var (name, columns) = MetadataSchema.Tables[table];
            int[] widths = [.. columns.Select(c => MetadataSchema.ColumnWidth(c, rows, heapSizes))];
            long size = ByteView.TableSize(rows[table], widths.Sum());
            if (!area.TryGet(at, size, $"表 {name}", out _)) break;
            if (table is 0x02 or 0x20 or 0x23) // 名前を持つ、わかりやすい3つの表だけ中身を読む
            {
                Node group = r.Node.Add(new Node($"表 {name}", area.Origin + at, size));
                for (uint row = 0; row < rows[table]; row++)
                {
                    long rowAt = at + row * (long)widths.Sum();
                    // TypeDefは名前空間が名前の次の列、AssemblyとAssemblyRefには名前空間がない。
                    int column = table switch { 0x02 => 1, 0x20 => 7, _ => 6 };
                    string text = ReadHeapString(area, rowAt, widths, column);
                    if (table == 0x02 && ReadHeapString(area, rowAt, widths, 2) is { Length: > 0 } ns)
                        text = $"{ns}.{text}";
                    group.Add(new Node($"[{row + 1}]", area.Origin + rowAt, widths.Sum(), text));
                    if (table == 0x02) types.Add(text);
                    else if (table == 0x20) assembly = text;
                    else references.Add(text);
                }
            }
            at += size;
        }
        return new PeMetadata(r.Node, rows, assembly, types, references);
    }

    private string ReadHeapString(ByteView area, long rowAt, int[] widths, int column)
    {
        ulong index = area.ReadUInt(rowAt + widths.Take(column).Sum(), widths[column], "#Stringsの添字") ?? 0;
        if (index == 0 || Cli!.Streams.FirstOrDefault(s => s.Name == "#Strings") is not { } heap) return "";
        return (long)index < heap.Size ? _view.ReadCString(heap.Offset + (long)index, "#Strings") ?? "" : "（範囲外）";
    }
}
