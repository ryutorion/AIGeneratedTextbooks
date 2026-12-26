// 第26章 Arm64ECとArm64X
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    public Node? Hybrid => field ??= ReadHybrid();

    private Node? ReadHybrid()
    {
        if (LoadConfig is not { } config || Coff is null || config["CHPEMetadataPointer"] is 0) return null;
        string kind = Coff.Machine == MachineArm64 ? "Arm64X" : "Arm64EC";
        var node = new Node("ハイブリッドPE", 0, 0, $"{kind}（Machineは{MachineName(Coff.Machine)}）");
        if (VaToRva(config["CHPEMetadataPointer"]) is { } rva
            && OpenRva(rva, 12, "ハイブリッドメタデータ") is { } r)
        {
            r.U32("Version");
            uint mapRva = r.U32("CodeMap", _ => "（RVA）");
            uint count = r.U32("CodeMapCount");
            node.Add(r.Node);
            if (OpenRva(mapRva, count * 8L, "コード範囲の表") is { } map)
            {
                r.Node.Add(map.Node);
                for (uint i = 0; i < count; i++)
                {
                    // 開始RVAの下位2ビットが、範囲に入っているコードの種類を表す。
                    map.U32("StartOffset", v => (v & 3) switch { 0 => "Arm64", 1 => "Arm64EC", 2 => "x64", _ => "?" }
                        + $" 0x{v & ~3u:X}から");
                    map.U32("Length");
                }
            }
        }
        if (ReadDynamicRelocations(config) is { } dynamic) node.Add(dynamic);
        return node;
    }

    /// <summary>x64プロセスに読み込まれるときだけ適用される、ヘッダーなどの書き換え一覧。</summary>
    private Node? ReadDynamicRelocations(PeLoadConfig config)
    {
        int section = (int)config["DynamicValueRelocTableSection"]; // 1から数える
        if (section == 0 || Sections?.Items.ElementAtOrDefault(section - 1) is not { } s) return null;
        long at = s.RawPointer + (long)config["DynamicValueRelocTableOffset"];
        if (_view.ReadUInt(at + 4, 4, "動的再配置のサイズ") is not { } size) return null;
        if (StructReader.Open(_view, at, 8 + (long)size, "動的再配置") is not { } r) return null;
        r.U32("Version");
        r.U32("Size");
        while (r.Remaining >= 12)
        {
            ulong symbol = r.U64("Symbol", v => v == 6 ? "ARM64X" : "");
            uint length = r.U32("BaseRelocSize");
            if (length > r.Remaining) { Diagnostics.Add(at, "動的再配置", "BaseRelocSizeが範囲を超えています"); break; }
            if (symbol != 6) { r.Bytes("（この本では扱わない種類）", (int)length); continue; }
            long end = r.Remaining - length;
            while (r.Remaining - end >= 8 && ReadArm64XBlock(r)) { }
            if (r.Remaining > end) r.Bytes("残り", (int)(r.Remaining - end));
        }
        return r.Node;
    }

    private bool ReadArm64XBlock(StructReader r)
    {
        long before = r.Remaining;
        uint page = r.U32("PageRVA");
        uint size = r.U32("BlockSize");
        if (size < 8 || size > before) { Diagnostics.Add(r.Node.Offset, "動的再配置", "BlockSizeが不正です"); return false; }
        while (before - r.Remaining + 2 <= size)
        {
            ushort entry = 0;
            // 位置12ビット、種類2ビット、サイズや倍率2ビット。
            entry = r.U16("書き換え", v => v == 0 ? "（詰め物）" : $"RVA 0x{page + (v & 0xFFF):X} "
                + ((v >> 12 & 3) switch { 0 => $"{1 << (int)(v >> 14)}バイトを0にする",
                    1 => $"{1 << (int)(v >> 14)}バイトを次の値にする", 2 => "次の値×倍率を足し引きする", _ => "?" }));
            if (entry == 0) continue;
            int length = (entry >> 12 & 3) switch { 1 => 1 << (entry >> 14), 2 => 2, _ => 0 };
            if (length == 4) r.U32("値");
            else if (length == 8) r.U64("値");
            else if (length == 2) r.U16("値");
            else if (length == 1) r.U8("値");
        }
        return true;
    }
}
