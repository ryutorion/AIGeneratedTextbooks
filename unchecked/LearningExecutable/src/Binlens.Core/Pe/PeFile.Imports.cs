// 第14章 インポート
namespace Binlens.Core.Pe;

/// <summary>名前か序数のどちらかで指定された、インポートする関数1つ。</summary>
public sealed record PeImport(string? Name, ushort? Ordinal, uint AddressRva);
public sealed record PeImportedDll(string Name, IReadOnlyList<PeImport> Functions);
public sealed record PeImportTable(Node Node, IReadOnlyList<PeImportedDll> Dlls);

public sealed partial class PeFile
{
    public PeImportTable? Imports => field ??= ReadImports();

    private PeImportTable? ReadImports()
    {
        if (Directory(DirectoryKind.Import) is not { } dir) return null;
        long table = MapRva(dir.Address, "インポートディレクトリ");
        if (table < 0) return null;
        var node = new Node("インポート", table, _view.Fit(table, dir.Size));
        var dlls = new List<PeImportedDll>();
        for (long at = table; ; at += 20)
        {
            if (StructReader.Open(_view, at, 20, "ディスクリプター") is not { } r) break;
            uint names = r.U32("OriginalFirstThunk", _ => "（RVA：インポート名表）");
            r.U32("TimeDateStamp");
            r.U32("ForwarderChain");
            uint nameRva = r.U32("Name", _ => "（RVA）");
            uint addresses = r.U32("FirstThunk", _ => "（RVA：インポートアドレス表）");
            if (nameRva == 0 && addresses == 0) break; // すべて0の項目が終端
            string name = ReadStringAt(nameRva, "DLL名") ?? "（読めない名前）";
            r.Node.Value = name;
            node.Add(r.Node);
            // 名前表がない古い形式では、アドレス表が名前表を兼ねる。
            dlls.Add(new PeImportedDll(name, ReadThunks(names != 0 ? names : addresses, addresses, r.Node)));
        }
        return new PeImportTable(node, dlls);
    }

    private List<PeImport> ReadThunks(uint namesRva, uint addressesRva, Node parent)
    {
        var functions = new List<PeImport>();
        if (MapRva(namesRva, "インポート名表") is not (>= 0 and var start)) return functions;
        int size = Optional!.Is64 ? 8 : 4;
        ulong ordinalBit = 1UL << (size * 8 - 1);
        for (long i = 0; ; i++)
        {
            if (_view.ReadUInt(start + i * size, size, "インポート名表の項目") is not { } thunk || thunk == 0) break;
            uint slot = (uint)(addressesRva + i * size);
            string text;
            if ((thunk & ordinalBit) != 0)
            {
                functions.Add(new PeImport(null, (ushort)thunk, slot));
                text = $"序数 {(ushort)thunk}";
            }
            else
            {
                // ヒント（2バイト）のあとに、0で終わる名前が続く。
                long hintAt = MapRva((uint)(thunk & 0x7FFFFFFF), "ヒントと名前");
                if (hintAt < 0) break;
                ulong hint = _view.ReadUInt(hintAt, 2, "ヒント") ?? 0;
                string? name = _view.ReadCString(hintAt + 2, "関数名");
                if (name is null) break;
                functions.Add(new PeImport(name, null, slot));
                text = $"{name}（ヒント {hint}）";
            }
            parent.Add(new Node($"[{i}]", start + i * size, size, $"{text}, アドレス表 RVA 0x{slot:X}"));
        }
        return functions;
    }
}
