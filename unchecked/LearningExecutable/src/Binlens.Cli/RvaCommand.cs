// 第13章 pe rvaコマンド
using Binlens.Core.Pe;

namespace Binlens.Cli;

public static class RvaCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var file = new PeFile(args.ReadFile());
        uint rva = (uint)args.Number(0, 0);
        var (offset, error) = file.TryMapRva(rva);
        output.WriteLine($"RVA 0x{rva:X} / VA 0x{(file.Optional?.ImageBase ?? 0) + rva:X}");
        output.WriteLine($"セクション: {file.SectionOf(rva)?.Name ?? "（なし）"}");
        output.WriteLine(offset is { } at ? $"ファイルオフセット: 0x{at:X}" : $"対応なし: {error}");
        return DiagnosticPrinter.Write(file.Diagnostics, output);
    }
}
