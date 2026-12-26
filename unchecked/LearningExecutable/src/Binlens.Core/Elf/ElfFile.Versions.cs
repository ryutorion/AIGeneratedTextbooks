// 第33章 シンボルのバージョン（GNU拡張）
namespace Binlens.Core.Elf;

public sealed record ElfVersions(Node Node, IReadOnlyDictionary<int, string> Names, IReadOnlyList<ushort> Indexes)
{
    /// <summary>「関数名@版」。「@@」は、名前だけで探されたときに選ばれる既定の版を表す。</summary>
    public string Decorate(int symbol, ElfSymbol s)
    {
        if (symbol >= Indexes.Count || (Indexes[symbol] & 0x7FFF) is var index && index < 2) return s.Name;
        bool isDefault = s.IsDefined && (Indexes[symbol] & 0x8000) == 0;
        return $"{s.Name}{(isDefault ? "@@" : "@")}{Names.GetValueOrDefault(index, "?")}";
    }
}

public sealed partial class ElfFile
{
    public ElfVersions? Versions => field ??= ReadVersions();

    private ElfVersions? ReadVersions()
    {
        if (Dynamic is not { } d || d[DtVerSym] is not { } versym) return null;
        var root = new Node("シンボルのバージョン", 0, 0);
        var names = new Dictionary<int, string>();
        if (d[DtVerDef] is { } def) ReadDefinitions(d, def, d[DtVerDefNum] ?? 0, names, root);
        if (d[DtVerNeed] is { } need) ReadNeeds(d, need, d[DtVerNeedNum] ?? 0, names, root);

        var indexes = new List<ushort>();
        var result = new ElfVersions(root, names, indexes);
        int count = DynamicSymbols.Count;
        if (MapAddress(versym, "DT_VERSYM") is not (>= 0 and var at)
            || StructReader.Open(_view, at, count * 2L, "シンボルごとの番号") is not { } r) return result;
        root.Add(r.Node);
        for (int i = 0; i < count; i++)
        {
            r.U16($"[{i}]", v =>
            {
                indexes.Add((ushort)v);
                return result.Decorate(i, DynamicSymbols[i]);
            });
        }
        return result;
    }

    /// <summary>自分が提供する版。</summary>
    private void ReadDefinitions(ElfDynamic d, ulong address, ulong count, Dictionary<int, string> names, Node root)
    {
        long at = MapAddress(address, "DT_VERDEF");
        for (ulong i = 0; i < count && at >= 0; i++)
        {
            if (StructReader.Open(_view, at, 20, "定義") is not { } r) return;
            r.U16("vd_version");
            r.U16("vd_flags", Core.Names.Flags((1, "BASE"), (2, "WEAK")));
            ushort index = r.U16("vd_ndx");
            r.U16("vd_cnt");
            r.U32("vd_hash");
            uint aux = r.U32("vd_aux", _ => "（この項目からの相対）");
            uint next = r.U32("vd_next", _ => "（この項目からの相対）");
            string name = ReadDynamicString(d, _view.ReadUInt(at + aux, 4, "vda_name") ?? ulong.MaxValue);
            r.Node.Value = $"番号{index & 0x7FFF} {name}";
            names[index & 0x7FFF] = name;
            root.Add(r.Node);
            if (next == 0) return;
            at += next;
        }
    }

    /// <summary>ほかのライブラリに求める版。</summary>
    private void ReadNeeds(ElfDynamic d, ulong address, ulong count, Dictionary<int, string> names, Node root)
    {
        long at = MapAddress(address, "DT_VERNEED");
        for (ulong i = 0; i < count && at >= 0; i++)
        {
            if (StructReader.Open(_view, at, 16, "要求") is not { } r) return;
            r.U16("vn_version");
            ushort auxCount = r.U16("vn_cnt");
            uint file = r.U32("vn_file");
            uint aux = r.U32("vn_aux", _ => "（この項目からの相対）");
            uint next = r.U32("vn_next", _ => "（この項目からの相対）");
            r.Node.Value = ReadDynamicString(d, file);
            root.Add(r.Node);
            long auxAt = at + aux;
            for (int k = 0; k < auxCount; k++)
            {
                if (StructReader.Open(_view, auxAt, 16, "版") is not { } a) return;
                a.U32("vna_hash");
                a.U16("vna_flags");
                ushort index = a.U16("vna_other");
                string name = ReadDynamicString(d, a.U32("vna_name").Value);
                uint auxNext = a.U32("vna_next");
                a.Node.Value = $"番号{index & 0x7FFF} {name}";
                names[index & 0x7FFF] = name;
                r.Node.Add(a.Node);
                if (auxNext == 0) break;
                auxAt += auxNext;
            }
            if (next == 0) return;
            at += next;
        }
    }

    /// <summary>版つきの名前。版の情報がないファイルでは、名前だけを返す。</summary>
    private string SymbolLabel(uint index) =>
        index == 0 ? "" : index >= DynamicSymbols.Count ? $"（範囲外のシンボル {index}）"
        : Versions?.Decorate((int)index, DynamicSymbols[(int)index]) ?? DynamicSymbols[(int)index].Name;
}
