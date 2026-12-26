// 第21章 デバッグディレクトリ
using System.Text;

namespace Binlens.Core.Pe;

public sealed record PeDebugInfo(Node Node, Guid? PdbId, uint PdbAge, string? PdbPath, bool Reproducible);

public sealed partial class PeFile
{
    private static readonly Func<ulong, string> DebugType = Names.Of(
        (2, "CODEVIEW"), (12, "VC_FEATURE"), (13, "POGO"), (14, "ILTCG"), (16, "REPRO"),
        (17, "EMBEDDED_PORTABLE_PDB"), (19, "PDB_CHECKSUM"), (20, "EX_DLLCHARACTERISTICS"));

    public PeDebugInfo? Debug => field ??= ReadDebug();

    private PeDebugInfo? ReadDebug()
    {
        if (Directory(DirectoryKind.Debug) is not { } dir) return null;
        if (MapRva(dir.Address, "デバッグディレクトリ") is not (>= 0 and var table)) return null;
        var node = new Node("デバッグディレクトリ", table, _view.Fit(table, dir.Size));
        Guid? id = null;
        uint age = 0;
        string? path = null;
        bool reproducible = false;
        for (uint i = 0; i < dir.Size / 28; i++)
        {
            if (StructReader.Open(_view, table + i * 28, 28, $"[{i}]") is not { } r) break;
            r.U32("Characteristics");
            r.U32("TimeDateStamp");
            r.U16("MajorVersion");
            r.U16("MinorVersion");
            uint type = r.U32("Type", DebugType);
            uint size = r.U32("SizeOfData");
            r.U32("AddressOfRawData", _ => "（RVA）");
            uint pointer = r.U32("PointerToRawData", _ => "（ファイルオフセット）");
            r.Node.Value = DebugType(type);
            node.Add(r.Node);
            if (type == 16) reproducible = true;
            if (type != 2 || StructReader.Open(_view, pointer, size, "CodeView情報") is not { } c) continue;
            r.Node.Add(c.Node);
            if (c.U32("Signature", v => v == 0x53445352 ? "\"RSDS\"" : "") != 0x53445352) continue;
            c.Bytes("GUID", 16, b => { id = new Guid(b); return id.ToString()!; });
            age = c.U32("Age");
            c.Bytes("Path", (int)c.Remaining, b => path = Encoding.UTF8.GetString(b).TrimEnd('\0'));
        }
        return new PeDebugInfo(node, id, age, path, reproducible);
    }
}
