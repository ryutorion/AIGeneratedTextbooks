// 第44章 エクスポートトライ
using System.Text;

namespace Binlens.Core.MachO;

public sealed record MachOExport(string Name, ulong Flags, ulong Address, string? ReexportedAs);
public sealed record MachOExportTable(Node Node, IReadOnlyList<MachOExport> Items);

public sealed partial class MachOFile
{
    public MachOExportTable? Exports => field ??= ReadExports();

    private MachOExportTable? ReadExports()
    {
        // 新方式では独立したコマンド、旧方式ではLC_DYLD_INFOの一部分。中身の形式は同じ。
        ByteView? area = OpenLinkEdit(LcDyldExportsTrie, "エクスポートトライ")
            ?? (DyldInfo is { ExportSize: > 0 } d ? _view.Slice(d.ExportOffset, d.ExportSize, "エクスポートトライ") : null);
        if (area is null) return null;
        var root = new Node("エクスポートトライ", area.Origin, area.Length);
        var items = new List<MachOExport>();
        var visited = new HashSet<long>();
        // 深い木でスタックを使い切らないよう、再帰ではなく自前の作業一覧でたどる。
        var pending = new Stack<(long Offset, string Prefix)>([(0, "")]);
        while (pending.TryPop(out var work))
        {
            if (!visited.Add(work.Offset))
            {
                area.Report(work.Offset, "エクスポートトライ", "同じ節に2回たどり着きました（循環か重複）");
                continue;
            }
            ReadTrieNode(area, work.Offset, work.Prefix, root, items, pending);
        }
        root.Value = $"{items.Count}個";
        return new MachOExportTable(root, items);
    }

    private void ReadTrieNode(ByteView area, long start, string prefix, Node root,
        List<MachOExport> items, Stack<(long, string)> pending)
    {
        long at = start, end = area.Length;
        if (Leb128.ReadUnsigned(area, ref at, end, "終端情報のサイズ") is not { } terminal) return;
        if (!area.Contains(at, ByteView.ToOffset(terminal)))
        {
            area.Report(start, "エクスポートトライ", "終端情報が範囲に収まりません");
            return;
        }
        long children = at + (long)terminal;
        string text = $"\"{prefix}\"";
        if (terminal > 0) // ここまでの文字列が、1つの名前として完成している
        {
            ulong flags = Leb128.ReadUnsigned(area, ref at, children, "フラグ") ?? 0;
            string? other = null;
            ulong value = Leb128.ReadUnsigned(area, ref at, children, "アドレス") ?? 0;
            if ((flags & 8) != 0) // 再エクスポート：アドレスの代わりにライブラリ番号と名前
            {
                other = area.ReadCString(at, "再エクスポート名") is { Length: > 0 } renamed ? renamed : prefix;
                text += $" 再エクスポート: {LibraryName((int)value)} の {other}";
            }
            else text += $" エクスポート: 0x{BaseAddress + value:X}, フラグ 0x{flags:X}";
            items.Add(new MachOExport(prefix, flags, (flags & 8) != 0 ? 0 : BaseAddress + value, other));
        }
        at = children;
        ulong count = area.ReadUInt(at++, 1, "子の数") ?? 0;
        var edges = new List<(string Edge, ulong Child)>();
        for (ulong i = 0; i < count; i++)
        {
            if (area.ReadCString(at, "枝の文字列") is not { } edge) break;
            at += Encoding.UTF8.GetByteCount(edge) + 1;
            if (Leb128.ReadUnsigned(area, ref at, end, "子の位置") is not { } child) break;
            edges.Add((edge, child));
        }
        // 節の長さは読み終えて初めてわかるので、項目はここで作る。
        Node node = root.Add(new Node($"節 0x{start:X}", area.Origin + start, at - start, text));
        foreach (var (edge, child) in edges) node.Add($"枝 \"{edge}\"", $"→ 節 0x{child:X}");
        foreach (var (edge, child) in Enumerable.Reverse(edges)) // 最初の子から処理されるよう逆順で積む
            pending.Push((ByteView.ToOffset(child), prefix + edge));
    }
}
