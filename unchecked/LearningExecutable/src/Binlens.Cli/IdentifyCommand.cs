// 第7章 identifyコマンド
using Binlens.Core;

namespace Binlens.Cli;

public static class IdentifyCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var (kind, reason) = FileIdentifier.Identify(args.ReadFile());
        output.WriteLine($"{kind}: {reason}");
        return kind == FileKind.Unknown ? 1 : 0;
    }
}
