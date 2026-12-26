// 第32章 elf lookupコマンド
using Binlens.Core.Elf;

namespace Binlens.Cli;

public static class ElfLookupCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        if (args.Rest.Length == 0) throw new FormatException("探す名前を指定してください");
        var file = new ElfFile(args.ReadFile());
        foreach (string line in file.Lookup(args.Rest[0])) output.WriteLine(line);
        return DiagnosticPrinter.Write(file.Diagnostics, output);
    }
}
