// 第3章 dumpコマンド
using Binlens.Core;

namespace Binlens.Cli;

public static class DumpCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        byte[] data = args.ReadFile();
        long offset = args.Number(0, 0);
        long length = args.Number(1, 256);
        foreach (string line in HexDump.FormatLines(data, offset, length))
            output.WriteLine(line);
        return 0;
    }
}
