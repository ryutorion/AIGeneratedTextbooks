// 第8章 peで始まるコマンドの共通部分
using Binlens.Core;
using Binlens.Core.Pe;

namespace Binlens.Cli;

public static class PeCommand
{
    public static Func<CommandArgs, TextWriter, int> Of(Func<PeFile, Node?> read) => (args, output) =>
    {
        var file = new PeFile(args.ReadFile());
        return NodePrinter.Write(read(file), file.Diagnostics, args, output);
    };
}
