// 第6章 readコマンド：u16:名前 のように並びを指定して読む
using Binlens.Core;

namespace Binlens.Cli;

public static class ReadCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var fields = args.Rest.Skip(1).Where(a => a.StartsWith('u') && a.Contains(':'))
            .Select(a => (Size: int.Parse(a[1..a.IndexOf(':')]) / 8, Name: a[(a.IndexOf(':') + 1)..]))
            .ToArray();
        var diagnostics = new Diagnostics();
        Endian endian = args.Rest.Contains("be") ? Endian.Big : Endian.Little;
        var view = new ByteView(args.ReadFile(), endian, diagnostics);
        StructReader? reader = StructReader.Open(
            view, args.Number(0, 0), fields.Sum(f => (long)f.Size), "指定した並び");
        foreach (var (size, name) in fields)
        {
            switch (size)
            {
                case 1: reader?.U8(name); break;
                case 2: reader?.U16(name); break;
                case 4: reader?.U32(name); break;
                case 8: reader?.U64(name); break;
                default: throw new FormatException($"型はu8、u16、u32、u64のどれかです: u{size * 8}");
            }
        }
        return NodePrinter.Write(reader?.Node, diagnostics, args, output);
    }
}
