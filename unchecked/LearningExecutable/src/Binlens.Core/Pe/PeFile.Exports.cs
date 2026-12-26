// 第15章 エクスポート
namespace Binlens.Core.Pe;

public sealed record PeExport(uint Ordinal, uint Rva, IReadOnlyList<string> Names, string? Forwarder);
public sealed record PeExportTable(Node Node, string DllName, IReadOnlyList<PeExport> Items);

public sealed partial class PeFile
{
    public PeExportTable? Exports => field ??= ReadExports();

    private PeExportTable? ReadExports()
    {
        if (Directory(DirectoryKind.Export) is not { } dir) return null;
        if (OpenRva(dir.Address, 40, "エクスポートディレクトリ") is not { } r) return null;
        r.U32("ExportFlags");
        r.U32("TimeDateStamp");
        r.U16("MajorVersion");
        r.U16("MinorVersion");
        string dllName = ReadStringAt(r.U32("Name", _ => "（RVA）"), "DLL名") ?? "";
        uint ordinalBase = r.U32("OrdinalBase");
        uint functionCount = r.U32("AddressTableEntries");
        uint nameCount = r.U32("NumberOfNamePointers");
        uint functionsRva = r.U32("ExportAddressTable", _ => "（RVA）");
        uint namesRva = r.U32("NamePointer", _ => "（RVA）");
        uint ordinalsRva = r.U32("OrdinalTable", _ => "（RVA）");
        r.Node.Value = dllName;

        // 名前の表と序数の表は並行している。i番目の名前が、アドレス表のどこを指すかを集める。
        var names = new Dictionary<uint, List<string>>();
        if (nameCount > 0
            && OpenRva(namesRva, nameCount * 4L, "名前ポインター表") is { } n
            && OpenRva(ordinalsRva, nameCount * 2L, "序数表") is { } o)
        {
            r.Node.Add(n.Node);
            r.Node.Add(o.Node);
            for (uint i = 0; i < nameCount; i++)
            {
                string? name = null;
                n.U32($"[{i}]", v => name = ReadStringAt((uint)v, "エクスポート名") ?? "（読めない名前）");
                ushort index = o.U16($"[{i}]", _ => name ?? "");
                if (index >= functionCount)
                    _view.Report(o.Node.Offset + i * 2, "序数表", $"添字{index}がアドレス表の外です");
                if (!names.TryGetValue(index, out var list)) names[index] = list = [];
                list.Add(name ?? "");
            }
        }

        var items = new List<PeExport>();
        if (functionCount > 0 && OpenRva(functionsRva, functionCount * 4L, "アドレス表") is { } f)
        {
            r.Node.Add(f.Node);
            for (uint i = 0; i < functionCount; i++)
            {
                List<string> own = names.GetValueOrDefault(i) ?? [];
                string? forwarder = null;
                uint rva = f.U32($"序数 {ordinalBase + i}", v =>
                {
                    if (v == 0) return "（欠番）";
                    // エクスポートディレクトリの範囲内を指すなら、コードではなく転送先の文字列。
                    if (v >= dir.Address && v - dir.Address < dir.Size)
                        forwarder = ReadStringAt((uint)v, "転送先");
                    string label = own.Count > 0 ? string.Join(", ", own) : "（名前なし）";
                    return forwarder is null ? label : $"{label} → {forwarder}";
                });
                if (rva != 0) items.Add(new PeExport(ordinalBase + i, rva, own, forwarder));
            }
        }
        return new PeExportTable(r.Node, dllName, items);
    }
}
