// 第6章 項目の木の表示
using Binlens.Core;

namespace Binlens.Cli;

public static class NodePrinter
{
    public static void Write(Node node, TextWriter output, int maxDepth = int.MaxValue, int depth = 0)
    {
        string place = node.Length > 0 ? $"{node.Offset:X8} {node.Length,6:X}" : new string(' ', 15);
        string value = node.Value.Length > 0 ? $" = {node.Value}" : "";
        output.WriteLine($"{place}  {new string(' ', depth * 2)}{node.Name}{value}");
        if (depth >= maxDepth) return;
        foreach (Node child in node.Children)
            Write(child, output, maxDepth, depth + 1);
    }

    /// <summary>木と診断を続けて書き出す。「--depth 数」で表示する深さを制限できる。</summary>
    public static int Write(Node? node, Diagnostics diagnostics, CommandArgs args, TextWriter output)
    {
        int option = Array.IndexOf(args.Rest, "--depth");
        int depth = option >= 0 ? (int)args.Number(option + 1, int.MaxValue) : int.MaxValue;
        if (node is null) output.WriteLine("この情報はファイルに含まれていません");
        else Write(node, output, depth);
        return DiagnosticPrinter.Write(diagnostics, output);
    }
}
