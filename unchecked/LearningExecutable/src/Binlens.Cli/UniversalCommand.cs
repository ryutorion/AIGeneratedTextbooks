// 第39章 macho universalコマンド
using Binlens.Core.MachO;

namespace Binlens.Cli;

public static class UniversalCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var file = new UniversalFile(args.ReadFile());
        foreach (UniversalSlice slice in file.Slices)
            if (new MachOFile(slice.View).Header is { } header) file.Node!.Add(header.Node);
        return NodePrinter.Write(file.Node, file.Diagnostics, args, output);
    }
}
