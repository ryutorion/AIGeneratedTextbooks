// 第36章 PIEと共有ライブラリの見分け
namespace Binlens.Core.Elf;

public sealed record ElfKind(Node Node, string Description, bool IsLibrary);

public sealed partial class ElfFile
{
    public ElfKind Kind => field ??= ReadKind();

    private ElfKind ReadKind()
    {
        bool pieFlag = ((Dynamic?[DtFlags1] ?? 0) & 0x08000000) != 0;
        bool interpreter = Segments?.Items.Any(s => s.Type == PtInterp) ?? false;
        string? soName = Dynamic?.SoName;
        (string text, bool library) = Header?.Type switch
        {
            1 => ("再配置可能ファイル（.o）", false),
            2 => ("位置固定の実行ファイル", false),
            3 when pieFlag => ("位置独立実行ファイル（PIE）", false),
            3 when interpreter && soName is null => ("位置独立実行ファイル（PIE）と推定", false),
            3 => ("共有ライブラリ", true),
            _ => ("不明", false),
        };
        var node = new Node("種別", 0, 0, text);
        node.Add("e_type", TypeName(Header?.Type ?? 0));
        node.Add("DF_1_PIE", pieFlag ? "あり" : "なし");
        node.Add("PT_INTERP", interpreter ? "あり" : "なし");
        node.Add("DT_SONAME", soName ?? "なし");
        return new ElfKind(node, text, library);
    }
}
