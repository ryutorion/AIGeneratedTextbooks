// 第27章 elfで始まるコマンドの共通部分
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Cli;

public static class ElfCommand
{
    public static Func<CommandArgs, TextWriter, int> Of(Func<ElfFile, Node?> read) => (args, output) =>
    {
        var file = new ElfFile(args.ReadFile());
        return NodePrinter.Write(read(file), file.Diagnostics, args, output);
    };
}
