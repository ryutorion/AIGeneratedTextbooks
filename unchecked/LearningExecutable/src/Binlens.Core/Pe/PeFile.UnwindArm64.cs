// 第20章 Arm64の例外情報
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    private Node? ReadArm64Unwind()
    {
        if (Directory(DirectoryKind.Exception) is not { } dir) return null;
        if (OpenRva(dir.Address, dir.Size, "関数表（.pdata）") is not { } r) return null;
        r.Node.Value = $"{dir.Size / 8}関数";
        for (uint i = 0; r.Remaining >= 8; i++)
        {
            r.U32($"[{i}] BeginAddress", _ => "（RVA）");
            uint data = r.U32("UnwindData", v => (v & 3) == 0 ? "（.xdataのRVA）" : DescribePacked((uint)v));
            if ((data & 3) == 0 && ReadArm64UnwindInfo(data) is { } info)
                r.Node.Children[^1].Add(info);
        }
        return r.Node;
    }

    /// <summary>典型的な関数は、.xdataを使わずに32ビットへ詰め込まれる。</summary>
    private static string DescribePacked(uint v) =>
        $"圧縮形式{((v & 3) == 2 ? "（断片）" : "")}: 長さ {(v >> 2 & 0x7FF) * 4}, 整数レジスター {v >> 16 & 15}個, "
        + $"浮動小数点 {v >> 13 & 7}, H={v >> 20 & 1}, CR={v >> 21 & 3}, フレーム {(v >> 23) * 16}バイト";

    private Node? ReadArm64UnwindInfo(uint rva)
    {
        if (MapRva(rva, ".xdata") is not (>= 0 and var at)) return null;
        if (_view.ReadUInt(at, 4, ".xdata") is not { } head) return null;
        ulong epilogs = head >> 22 & 31, words = head >> 27;
        bool extended = epilogs == 0 && words == 0;
        if (extended)
        {
            if (_view.ReadUInt(at + 4, 4, ".xdataの拡張部") is not { } ext) return null;
            (epilogs, words) = (ext & 0xFFFF, ext >> 16 & 0xFF);
        }
        bool hasHandler = (head >> 20 & 1) != 0, single = (head >> 21 & 1) != 0;
        long scopes = single ? 0 : (long)epilogs;
        long size = 4 + (extended ? 4 : 0) + scopes * 4 + (long)words * 4 + (hasHandler ? 4 : 0);
        if (StructReader.Open(_view, at, size, ".xdata") is not { } r) return null;
        r.U32("ヘッダー", v => $"関数の長さ {(v & 0x3FFFF) * 4}, 版 {v >> 18 & 3}, X={v >> 20 & 1}, "
            + $"E={v >> 21 & 1}, エピローグ {v >> 22 & 31}, コード {v >> 27}語");
        if (extended) r.U32("拡張部");
        for (long i = 0; i < scopes; i++)
            r.U32($"エピローグ[{i}]", v => $"開始 {(v & 0x3FFFF) * 4}, コードの添字 {v >> 22}");
        r.Bytes("アンワインドコード", (int)words * 4, DescribeArm64Codes);
        if (hasHandler) r.U32("例外ハンドラー", _ => "（RVA）");
        return r.Node;
    }

    private static string DescribeArm64Codes(byte[] codes)
    {
        var names = new List<string>();
        for (int i = 0; i < codes.Length;)
        {
            byte b = codes[i];
            var (name, length) = b switch
            {
                < 0x20 => ($"alloc_s {(b & 31) * 16}", 1),
                < 0x40 => ($"save_r19r20_x {(b & 31) * 8}", 1),
                < 0x80 => ($"save_fplr {(b & 63) * 8}", 1),
                < 0xC0 => ($"save_fplr_x {((b & 63) + 1) * 8}", 1),
                < 0xC8 => ("alloc_m", 2),
                < 0xCC => ("save_regp", 2),
                < 0xD0 => ("save_regp_x", 2),
                < 0xD4 => ("save_reg", 2),
                < 0xD6 => ("save_reg_x", 2),
                < 0xD8 => ("save_lrpair", 2),
                < 0xDA => ("save_fregp", 2),
                < 0xDC => ("save_fregp_x", 2),
                < 0xDE => ("save_freg", 2),
                0xDE => ("save_freg_x", 2),
                0xDF => ("alloc_z", 2),
                0xE0 => ("alloc_l", 4),
                0xE1 => ("set_fp", 1),
                0xE2 => ("add_fp", 2),
                0xE3 => ("nop", 1),
                0xE4 => ("end", 1),
                0xE5 => ("end_c", 1),
                0xE6 => ("save_next", 1),
                0xE7 => ("save_any_reg", 3),
                0xFC => ("pac_sign_lr", 1),
                _ => ($"0x{b:X2}", 1),
            };
            names.Add(name);
            i += length;
            if (b == 0xE4) break; // 残りは詰め物か、別のエピローグ用のコード
        }
        return string.Join("; ", names);
    }
}
