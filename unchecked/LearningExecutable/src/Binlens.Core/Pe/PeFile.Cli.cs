// 第24章 CLIヘッダーとメタデータのストリーム
using System.Text;

namespace Binlens.Core.Pe;

public sealed record MetadataStream(string Name, long Offset, long Size);
public sealed record CliHeader(Node Node, uint EntryPointToken, string RuntimeVersion,
    IReadOnlyList<MetadataStream> Streams);

public sealed partial class PeFile
{
    private static readonly Func<ulong, string> CliFlags = Names.Flags(
        (0x1, "ILONLY"), (0x2, "32BITREQUIRED"), (0x8, "STRONGNAMESIGNED"),
        (0x10, "NATIVE_ENTRYPOINT"), (0x20000, "32BITPREFERRED"));

    public CliHeader? Cli => field ??= ReadCli();

    private CliHeader? ReadCli()
    {
        if (Directory(DirectoryKind.ClrRuntime) is not { } dir) return null;
        if (OpenRva(dir.Address, 72, "CLIヘッダー") is not { } r) return null;
        r.U32("cb");
        r.U16("MajorRuntimeVersion");
        r.U16("MinorRuntimeVersion");
        uint metadataRva = r.U32("MetaData", _ => "（RVA）");
        uint metadataSize = r.U32("MetaData.Size");
        r.U32("Flags", CliFlags);
        uint token = r.U32("EntryPointToken", v => $"表 0x{v >> 24:X2} の {v & 0xFFFFFF}行目");
        foreach (string name in (string[])["Resources", "StrongNameSignature", "CodeManagerTable",
            "VTableFixups", "ExportAddressTableJumps", "ManagedNativeHeader"])
        {
            r.U32(name, v => v == 0 ? "" : "（RVA）");
            r.U32(name + ".Size");
        }
        var streams = new List<MetadataStream>();
        string version = "";
        if (MapRva(metadataRva, "メタデータ") is >= 0 and var at
            && _view.Slice(at, metadataSize, "メタデータ") is { } area)
            version = ReadMetadataRoot(area, r.Node, streams);
        return new CliHeader(r.Node, token, version, streams);
    }

    private static string ReadMetadataRoot(ByteView area, Node parent, List<MetadataStream> streams)
    {
        if (area.ReadUInt(12, 4, "版の文字列の長さ") is not { } length) return "";
        if (StructReader.Open(area, 0, (long)length + 20, "メタデータルート") is not { } r) return "";
        parent.Add(r.Node);
        string version = "";
        if (r.U32("Signature", v => v == 0x424A5342 ? "\"BSJB\"" : "不正な署名") != 0x424A5342) return "";
        r.U16("MajorVersion");
        r.U16("MinorVersion");
        r.U32("Reserved");
        r.U32("Length");
        r.Bytes("Version", (int)length, b => version = Encoding.UTF8.GetString(b).TrimEnd('\0'));
        r.U16("Flags");
        ushort count = r.U16("Streams");
        long at = (long)length + 20;
        for (int i = 0; i < count; i++)
        {
            // 名前は0で終わり、4バイト境界まで詰め物が入る。最長32バイト。
            if (area.ReadCString(at + 8, "ストリーム名", 32) is not { } name) break;
            int padded = (name.Length + 4) & ~3;
            if (StructReader.Open(area, at, 8 + padded, "ストリーム") is not { } s) break;
            uint offset = s.U32("Offset", _ => "（メタデータルートからの相対）");
            uint size = s.U32("Size");
            s.Bytes("Name", padded, _ => name);
            s.Node.Value = name;
            r.Node.Add(s.Node);
            if (area.Contains(offset, size)) streams.Add(new MetadataStream(name, area.Origin + offset, size));
            else area.Report(at, $"ストリーム {name}", "メタデータの範囲に収まりません");
            at += 8 + padded;
        }
        return version;
    }
}
