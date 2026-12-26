// 第5章 intコマンド（境界検査つき）
using Binlens.Core;

namespace Binlens.Cli;

public static class IntCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var diagnostics = new Diagnostics();
        Endian endian = args.Rest.Contains("be") ? Endian.Big : Endian.Little;
        var view = new ByteView(args.ReadFile(), endian, diagnostics);
        ulong? value = view.ReadUInt(args.Number(0, 0), (int)args.Number(1, 4), "整数");
        if (value is { } v) output.WriteLine($"0x{v:X} ({v})");
        return DiagnosticPrinter.Write(diagnostics, output);
    }
}
