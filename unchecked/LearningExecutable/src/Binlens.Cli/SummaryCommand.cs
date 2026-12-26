// 第47章 summaryコマンド
using Binlens.Core.Model;

namespace Binlens.Cli;

public static class SummaryCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        if (Summarizer.Summarize(args.ReadFile()) is not { } s)
        {
            output.WriteLine("PE、ELF、Mach-Oのどれでもありません");
            return 1;
        }
        output.WriteLine($"形式      {s.Format} / {s.Cpu} / {s.Kind}");
        output.WriteLine("配置");
        foreach (MappedRegion r in s.Regions)
            output.WriteLine($"  {r.Access} {r.Name,-13} ファイル 0x{r.FileOffset:X}+0x{r.FileSize:X} → メモリ 0x{r.Address:X}+0x{r.MemorySize:X}");
        output.WriteLine($"依存      {(s.Libraries.Count == 0 ? "なし" : string.Join(", ", s.Libraries))}");
        output.WriteLine($"インポート {s.Imports.Count}個");
        foreach (ImportedName i in s.Imports.Take(5))
            output.WriteLine($"  {i.Name} ← {i.Library ?? "（記録なし）"}");
        output.WriteLine($"エクスポート {s.Exports.Count}個");
        foreach (ExportedName e in s.Exports.Take(5))
            output.WriteLine($"  {e.Name} {(e.Forward is null ? $"0x{e.Address:X}" : $"→ {e.Forward}")}");
        output.WriteLine($"書き換え  {s.FixupCount}か所");
        foreach (string note in s.Notes) output.WriteLine($"備考      {note}");
        return DiagnosticPrinter.Write(s.Diagnostics, output);
    }
}
