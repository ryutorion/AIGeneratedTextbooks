// 第48章 ファイル全体を1本の木にまとめる
using Binlens.Core.Elf;
using Binlens.Core.MachO;
using Binlens.Core.Pe;

namespace Binlens.Core.Model;

public static class FileTree
{
    /// <summary>読み取れたすべての項目と診断を返す。未知の形式では空の木になる。</summary>
    public static (Node Root, Diagnostics Diagnostics) Build(ReadOnlyMemory<byte> data)
    {
        var (kind, reason) = FileIdentifier.Identify(data);
        var root = new Node(kind.ToString(), 0, data.Length, reason);
        var diagnostics = new Diagnostics();
        Node?[] parts = [];
        switch (kind)
        {
            case FileKind.Pe:
                var pe = new PeFile(data);
                diagnostics = pe.Diagnostics;
                parts = [pe.Dos?.Node, pe.Rich, pe.Coff?.Node, pe.Optional?.Node, pe.Directories?.Node,
                    pe.Sections?.Node, pe.Imports?.Node, pe.Exports?.Node, pe.Relocations?.Node, pe.Resources,
                    pe.Tls, pe.Unwind, pe.Debug?.Node, pe.LoadConfig?.Node, pe.Signature, pe.Cli?.Node,
                    pe.Metadata?.Node, pe.Hybrid];
                break;
            case FileKind.Elf:
                var elf = new ElfFile(data);
                diagnostics = elf.Diagnostics;
                parts = [elf.Header?.Node, elf.Segments?.Node, elf.Sections?.Node, elf.SymbolTables,
                    elf.Dynamic?.Node, elf.Hash?.Node, elf.Versions?.Node, elf.Relocations?.Node, elf.Plt, elf.Kind.Node];
                break;
            case FileKind.MachO:
                var macho = new MachOFile(data);
                diagnostics = macho.Diagnostics;
                parts = MachOParts(macho);
                break;
            case FileKind.Universal:
                var universal = new UniversalFile(data);
                diagnostics = universal.Diagnostics;
                parts = [universal.Node, .. universal.Slices.SelectMany(s => MachOParts(new MachOFile(s.View)))];
                break;
        }
        foreach (Node part in parts.OfType<Node>()) root.Add(part);
        return (root, diagnostics);
    }

    private static Node?[] MachOParts(MachOFile f) =>
        [f.Header?.Node, f.Segments?.Node, f.Symbols?.Node, f.Dylibs.Node, f.DyldInfo?.Node,
            f.ChainedFixups?.Node, f.Exports?.Node, f.CodeSignature];

    /// <summary>指定した位置を含む項目のうち、いちばん狭いものまでの道筋を返す。</summary>
    public static IReadOnlyList<Node> PathTo(Node root, long offset)
    {
        List<Node> best = [];
        long bestLength = long.MaxValue;
        var path = new List<Node>();
        Visit(root);
        return best;

        void Visit(Node node)
        {
            path.Add(node);
            // 参照先のデータは親の範囲の外にあるので、親が外れていても子を調べる。
            if (node.Length > 0 && offset >= node.Offset && offset < node.Offset + node.Length
                && node.Length <= bestLength)
            {
                bestLength = node.Length;
                best = [.. path];
            }
            foreach (Node child in node.Children) Visit(child);
            path.RemoveAt(path.Count - 1);
        }
    }
}
