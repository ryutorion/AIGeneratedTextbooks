// 第4章 intコマンド
using Binlens.Core;

namespace Binlens.Cli;

public static class IntCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        byte[] data = args.ReadFile();
        int offset = (int)args.Number(0, 0);
        int size = (int)args.Number(1, 4);
        Endian endian = args.Rest.Contains("be") ? Endian.Big : Endian.Little;
        ulong value = Integers.Read(data.AsSpan(offset, size), endian);
        output.WriteLine($"0x{value:X} ({value})");
        return 0;
    }
}
