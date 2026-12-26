// 第12章 セクションテーブル
using System.Text;

namespace Binlens.Core.Pe;

public sealed record PeSection(string Name, uint VirtualSize, uint VirtualAddress,
    uint RawSize, uint RawPointer, uint Characteristics);

public sealed record PeSectionTable(Node Node, IReadOnlyList<PeSection> Items);

public sealed partial class PeFile
{
    private static readonly Func<ulong, string> SectionFlags = Names.Flags(
        (0x20, "CODE"), (0x40, "INITIALIZED_DATA"), (0x80, "UNINITIALIZED_DATA"),
        (0x02000000, "DISCARDABLE"), (0x10000000, "SHARED"),
        (0x20000000, "EXECUTE"), (0x40000000, "READ"), (0x80000000, "WRITE"));

    public PeSectionTable? Sections => field ??= ReadSections();

    private PeSectionTable? ReadSections()
    {
        if (Coff is null) return null;
        // 場所はSizeOfOptionalHeaderから求める。オプショナルヘッダーの実サイズを仮定しない。
        long start = Coff.OptionalOffset + Coff.OptionalSize;
        var node = new Node("セクションテーブル", start, _view.Fit(start, Coff.SectionCount * 40));
        var items = new List<PeSection>();
        for (int i = 0; i < Coff.SectionCount; i++)
        {
            if (StructReader.Open(_view, start + i * 40, 40, $"[{i + 1}]") is not { } r) break;
            string name = "";
            r.Bytes("Name", 8, b => name = Encoding.UTF8.GetString(b).TrimEnd('\0'));
            uint virtualSize = r.U32("VirtualSize");
            uint address = r.U32("VirtualAddress", _ => "（RVA）");
            uint rawSize = r.U32("SizeOfRawData");
            uint rawPointer = r.U32("PointerToRawData", _ => "（ファイルオフセット）");
            r.U32("PointerToRelocations");
            r.U32("PointerToLinenumbers");
            r.U16("NumberOfRelocations");
            r.U16("NumberOfLinenumbers");
            uint flags = r.U32("Characteristics", SectionFlags);
            r.Node.Value = $"{name,-8} RVA 0x{address:X}+0x{virtualSize:X}, ファイル 0x{rawPointer:X}+0x{rawSize:X}";
            if (rawSize != 0 && !_view.Contains(rawPointer, rawSize))
                _view.Report(rawPointer, $"セクション {name}", "中身がファイルに収まりません");
            node.Add(r.Node);
            items.Add(new PeSection(name, virtualSize, address, rawSize, rawPointer, flags));
        }
        return new PeSectionTable(node, items);
    }
}
