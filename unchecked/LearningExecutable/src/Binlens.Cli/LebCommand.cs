// 第41章 lebコマンド
using Binlens.Core;

namespace Binlens.Cli;

public static class LebCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var diagnostics = new Diagnostics();
        var view = new ByteView(args.ReadFile(), Endian.Little, diagnostics);
        long start = args.Number(0, 0), at = start;
        if (Leb128.ReadUnsigned(view, ref at, view.Length, "ULEB128") is { } unsigned)
            output.WriteLine($"ULEB128: 0x{unsigned:X} ({unsigned}), {at - start}バイト");
        at = start;
        if (Leb128.ReadSigned(view, ref at, view.Length, "SLEB128") is { } signed)
            output.WriteLine($"SLEB128: {signed}, {at - start}バイト");
        return DiagnosticPrinter.Write(diagnostics, output);
    }
}
