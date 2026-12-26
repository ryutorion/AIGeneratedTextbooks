// 第11章 データディレクトリ
namespace Binlens.Core.Pe;

public enum DirectoryKind
{
    Export, Import, Resource, Exception, Certificate, BaseRelocation, Debug, Architecture,
    GlobalPtr, Tls, LoadConfig, BoundImport, ImportAddressTable, DelayImport, ClrRuntime, Reserved,
}

/// <summary>Address は通常RVA。Certificate のときだけファイルオフセット。</summary>
public readonly record struct DataDirectory(uint Address, uint Size, long EntryOffset);

public sealed record DirectoryTable(Node Node, IReadOnlyList<DataDirectory> Items);

public sealed partial class PeFile
{
    public DirectoryTable? Directories => field ??= ReadDirectories();

    /// <summary>項目がない、または空なら null。</summary>
    public DataDirectory? Directory(DirectoryKind kind) =>
        Directories is { } d && (int)kind < d.Items.Count && d.Items[(int)kind] is { Address: not 0 } item
            ? item : null;

    private DirectoryTable? ReadDirectories()
    {
        if (Optional is null || Coff is null) return null;
        // 個数は、宣言された値と、オプショナルヘッダーに実際に入る数の小さいほうにする。
        long room = (Coff.OptionalOffset + Coff.OptionalSize - Optional.DirectoriesOffset) / 8;
        long count = Math.Min(Optional.DirectoryCount, room);
        if (count < Optional.DirectoryCount)
            _view.Report(Optional.DirectoriesOffset - 4, "NumberOfRvaAndSizes",
                $"{Optional.DirectoryCount}個と書かれていますが、{room}個しか入りません");
        if (StructReader.Open(_view, Optional.DirectoriesOffset, count * 8, "データディレクトリ") is not { } r)
            return null;
        var items = new List<DataDirectory>();
        for (int i = 0; i < count; i++)
        {
            string name = i < 16 ? ((DirectoryKind)i).ToString() : $"[{i}]";
            string unit = i == (int)DirectoryKind.Certificate ? "（ファイルオフセット）" : "（RVA）";
            Field<uint> address = r.U32(name, v => v == 0 ? "" : unit);
            uint size = r.U32(name + ".Size");
            items.Add(new DataDirectory(address, size, address.Offset));
        }
        return new DirectoryTable(r.Node, items);
    }
}
