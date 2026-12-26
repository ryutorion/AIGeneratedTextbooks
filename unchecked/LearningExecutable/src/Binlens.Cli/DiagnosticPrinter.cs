// 第5章 診断の表示
using Binlens.Core;

namespace Binlens.Cli;

public static class DiagnosticPrinter
{
    /// <summary>診断を書き出し、終了コード（診断があれば1）を返す。</summary>
    public static int Write(Diagnostics diagnostics, TextWriter output)
    {
        foreach (Diagnostic d in diagnostics.Items)
            output.WriteLine($"診断 {d}");
        return diagnostics.Items.Count == 0 ? 0 : 1;
    }
}
