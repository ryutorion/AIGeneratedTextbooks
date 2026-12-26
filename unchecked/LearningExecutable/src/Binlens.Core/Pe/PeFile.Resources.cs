// 第17章 リソース
using System.Text;

namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    private static readonly string[] ResourceLevels = ["種類", "名前", "言語"];

    private static readonly Func<ulong, string> ResourceType = Names.Of(
        (1, "CURSOR"), (2, "BITMAP"), (3, "ICON"), (4, "MENU"), (5, "DIALOG"), (6, "STRING"),
        (9, "ACCELERATOR"), (10, "RCDATA"), (11, "MESSAGETABLE"), (12, "GROUP_CURSOR"),
        (14, "GROUP_ICON"), (16, "VERSION"), (24, "MANIFEST"));

    public Node? Resources => field ??= ReadResources();

    private Node? ReadResources()
    {
        if (Directory(DirectoryKind.Resource) is not { } dir) return null;
        if (MapRva(dir.Address, "リソース") is not (>= 0 and var at)) return null;
        // 内部の位置はすべてリソース領域の先頭からの相対値なので、領域だけの窓を作る。
        if (_view.Slice(at, dir.Size, "リソース") is not { } area) return null;
        var root = new Node("リソース", at, dir.Size);
        ReadResourceDirectory(area, 0, 0, root, []);
        return root;
    }

    private void ReadResourceDirectory(ByteView area, uint offset, int level, Node parent, HashSet<uint> visited)
    {
        if (level >= ResourceLevels.Length || !visited.Add(offset))
        {
            area.Report(offset, "リソースディレクトリ", "同じ場所を再び指しているか、3階層より深くなっています");
            return;
        }
        if (StructReader.Open(area, offset, 16, "ディレクトリ") is not { } r) return;
        r.U32("Characteristics");
        r.U32("TimeDateStamp");
        r.U16("MajorVersion");
        r.U16("MinorVersion");
        int count = r.U16("NumberOfNamedEntries") + r.U16("NumberOfIdEntries");
        parent.Add(r.Node);
        for (uint i = 0; i < count; i++)
        {
            if (StructReader.Open(area, offset + 16 + i * 8L, 8, ResourceLevels[level]) is not { } e) return;
            uint id = e.U32("NameOrId");
            uint target = e.U32("OffsetToData", v => (v & 0x80000000) != 0 ? "（次の階層）" : "（データ）");
            e.Node.Value = (id & 0x80000000) != 0 ? ReadResourceName(area, id & 0x7FFFFFFF)
                : level == 0 ? $"{id} {ResourceType(id)}" : $"{id}";
            parent.Add(e.Node);
            if ((target & 0x80000000) != 0)
                ReadResourceDirectory(area, target & 0x7FFFFFFF, level + 1, e.Node, visited);
            else
                ReadResourceData(area, target, e.Node);
        }
    }

    /// <summary>名前は、文字数（2バイト）のあとにUTF-16で続く。0で終わらない。</summary>
    private static string ReadResourceName(ByteView area, uint offset)
    {
        if (area.ReadUInt(offset, 2, "リソース名の長さ") is not { } length) return "（読めない名前）";
        return area.TryGet(offset + 2L, (long)length * 2, "リソース名", out var bytes)
            ? $"\"{Encoding.Unicode.GetString(bytes)}\"" : "（読めない名前）";
    }

    private void ReadResourceData(ByteView area, uint offset, Node parent)
    {
        if (StructReader.Open(area, offset, 16, "データエントリ") is not { } r) return;
        uint rva = r.U32("DataRVA", _ => "（RVA：ここだけは相対値ではない）");
        uint size = r.U32("Size");
        r.U32("CodePage");
        r.U32("Reserved");
        parent.Add(r.Node);
        if (MapRva(rva, "リソースの中身") is >= 0 and var at && _view.TryGet(at, size, "リソースの中身", out _))
            r.Node.Add(new Node("中身", at, size));
    }
}
