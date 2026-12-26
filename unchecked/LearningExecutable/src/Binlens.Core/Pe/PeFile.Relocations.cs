// 第16章 ベース再配置
namespace Binlens.Core.Pe;

public readonly record struct PeRelocation(uint Rva, int Type);
public sealed record PeRelocationTable(Node Node, IReadOnlyList<PeRelocation> Items);

public sealed partial class PeFile
{
    private static readonly Func<ulong, string> RelocationType = Names.Of(
        (0, "ABSOLUTE（詰め物）"), (3, "HIGHLOW"), (10, "DIR64"));

    public PeRelocationTable? Relocations => field ??= ReadRelocations();

    private PeRelocationTable? ReadRelocations()
    {
        if (Directory(DirectoryKind.BaseRelocation) is not { } dir) return null;
        if (OpenRva(dir.Address, dir.Size, "ベース再配置") is not { } r) return null;
        var items = new List<PeRelocation>();
        while (r.Remaining >= 8)
        {
            uint page = r.U32("PageRVA");
            uint size = r.U32("BlockSize");
            if (size < 8 || size - 8 > r.Remaining || size % 2 != 0)
            {
                Diagnostics.Add(r.Node.Offset, "ベース再配置", $"BlockSize 0x{size:X}が不正なため、続きを読めません");
                break;
            }
            for (uint i = 0; i < (size - 8) / 2; i++)
                r.U16($"[{i}]", v =>
                {
                    int type = (int)(v >> 12);
                    uint rva = page + (uint)(v & 0xFFF);
                    if (type != 0) items.Add(new PeRelocation(rva, type));
                    return type == 0 ? RelocationType(0) : $"{RelocationType((ulong)type)} RVA 0x{rva:X}";
                });
        }
        r.Node.Value = $"{items.Count}か所";
        return new PeRelocationTable(r.Node, items);
    }
}
