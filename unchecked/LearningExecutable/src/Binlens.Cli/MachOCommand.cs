// 第37章 machoで始まるコマンドの共通部分
using Binlens.Core;
using Binlens.Core.MachO;

namespace Binlens.Cli;

public static class MachOCommand
{
    public static Func<CommandArgs, TextWriter, int> Of(Func<MachOFile, Node?> read) => (args, output) =>
    {
        var file = new MachOFile(args.ReadFile());
        return NodePrinter.Write(read(file), file.Diagnostics, args, output);
    };
}
