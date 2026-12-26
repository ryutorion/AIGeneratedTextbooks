// 第3章 コマンドの一覧と振り分け
namespace Binlens.Cli;

/// <summary>コマンド名を取り除いた残りの引数。</summary>
public sealed record CommandArgs(string File, string[] Rest)
{
    public byte[] ReadFile() => System.IO.File.ReadAllBytes(File);

    public long Number(int index, long defaultValue) =>
        index < Rest.Length ? ParseNumber(Rest[index]) : defaultValue;

    public static long ParseNumber(string text) =>
        text.StartsWith("0x", StringComparison.OrdinalIgnoreCase)
            ? Convert.ToInt64(text[2..], 16)
            : long.Parse(text);
}

public sealed record Command(string Name, string Help, Func<CommandArgs, TextWriter, int> Run);

public static class App
{
    public static readonly Command[] Commands =
    [
        new("dump", "[位置] [長さ]  16進ダンプ", DumpCommand.Run),
        new("int", "位置 サイズ [be]  整数を読む", IntCommand.Run), // 第4章
        new("read", "位置 型:名前 ...  並びを指定して読む", ReadCommand.Run), // 第6章
        new("identify", "ファイル形式を判別する", IdentifyCommand.Run), // 第7章
        new("pe dos", "DOSヘッダー", PeCommand.Of(f => f.Dos?.Node)), // 第8章
        new("pe rich", "Richヘッダー（非公開の構造）", PeCommand.Of(f => f.Rich)), // 第8章
        new("pe coff", "COFFファイルヘッダー", PeCommand.Of(f => f.Coff?.Node)), // 第9章
        new("pe optional", "オプショナルヘッダー", PeCommand.Of(f => f.Optional?.Node)), // 第10章
        new("pe directories", "データディレクトリ", PeCommand.Of(f => f.Directories?.Node)), // 第11章
        new("pe sections", "セクションテーブル", PeCommand.Of(f => f.Sections?.Node)), // 第12章
        new("pe rva", "RVA  RVAをファイルオフセットに変換する", RvaCommand.Run), // 第13章
        new("pe imports", "インポート", PeCommand.Of(f => f.Imports?.Node)), // 第14章
        new("pe exports", "エクスポート", PeCommand.Of(f => f.Exports?.Node)), // 第15章
        new("pe relocs", "ベース再配置", PeCommand.Of(f => f.Relocations?.Node)), // 第16章
        new("pe resources", "リソース", PeCommand.Of(f => f.Resources)), // 第17章
        new("pe tls", "TLS", PeCommand.Of(f => f.Tls)), // 第18章
        new("pe unwind", "例外情報", PeCommand.Of(f => f.Unwind)), // 第19章
        new("pe debug", "デバッグ情報", PeCommand.Of(f => f.Debug?.Node)), // 第21章
        new("pe loadconfig", "Load Config", PeCommand.Of(f => f.LoadConfig?.Node)), // 第22章
        new("pe signature", "Authenticode署名", PeCommand.Of(f => f.Signature)), // 第23章
        new("pe cli", "CLIヘッダーとメタデータ", PeCommand.Of(f => f.Cli?.Node)), // 第24章
        new("pe metadata", "メタデータの表", PeCommand.Of(f => f.Metadata?.Node)), // 第25章
        new("pe hybrid", "Arm64EC / Arm64X", PeCommand.Of(f => f.Hybrid)), // 第26章
        new("elf header", "ELFヘッダー", ElfCommand.Of(f => f.Header?.Node)), // 第27章
        new("elf segments", "プログラムヘッダー", ElfCommand.Of(f => f.Segments?.Node)), // 第28章
        new("elf sections", "セクションヘッダー", ElfCommand.Of(f => f.Sections?.Node)), // 第29章
        new("elf symbols", "シンボル表", ElfCommand.Of(f => f.SymbolTables)), // 第30章
        new("elf dynamic", "動的セクション", ElfCommand.Of(f => f.Dynamic?.Node)), // 第31章
        new("elf hash", "ハッシュ表", ElfCommand.Of(f => f.Hash?.Node)), // 第32章
        new("elf lookup", "名前  ハッシュ表でシンボルを探す", ElfLookupCommand.Run), // 第32章
        new("elf versions", "シンボルのバージョン", ElfCommand.Of(f => f.Versions?.Node)), // 第33章
        new("elf relocs", "再配置", ElfCommand.Of(f => f.Relocations?.Node)), // 第34章
        new("elf plt", "PLTとGOT", ElfCommand.Of(f => f.Plt)), // 第35章
        new("elf kind", "PIEか共有ライブラリか", ElfCommand.Of(f => f.Kind.Node)), // 第36章
        new("macho commands", "ヘッダーとロードコマンド", MachOCommand.Of(f => f.Header?.Node)), // 第37章
        new("macho segments", "セグメントとセクション", MachOCommand.Of(f => f.Segments?.Node)), // 第38章
        new("macho universal", "Universal Binaryの中身", UniversalCommand.Run), // 第39章
        new("macho symbols", "シンボル表", MachOCommand.Of(f => f.Symbols?.Node)), // 第40章
        new("macho dylibs", "依存ライブラリ", MachOCommand.Of(f => f.Dylibs.Node)), // 第40章
        new("leb", "位置  可変長整数を読む", LebCommand.Run), // 第41章
        new("macho dyldinfo", "dyldの情報（旧方式）", MachOCommand.Of(f => f.DyldInfo?.Node)), // 第42章
        new("macho fixups", "chained fixups", MachOCommand.Of(f => f.ChainedFixups?.Node)), // 第43章
        new("macho exports", "エクスポートトライ", MachOCommand.Of(f => f.Exports?.Node)), // 第44章
        new("macho signature", "コード署名", MachOCommand.Of(f => f.CodeSignature)), // 第45章
        new("summary", "3形式に共通する要約", SummaryCommand.Run), // 第47章
    ];

    public static int Run(string[] args, TextWriter output)
    {
        // 「pe imports」のような2語のコマンドを先に探す。
        for (int words = 2; words >= 1; words--)
        {
            if (args.Length <= words) continue;
            string name = string.Join(' ', args.Take(words));
            Command? command = Commands.FirstOrDefault(c => c.Name == name);
            if (command is null) continue;
            try
            {
                return command.Run(new CommandArgs(args[words], args[(words + 1)..]), output);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or FormatException)
            {
                output.WriteLine($"エラー: {e.Message}");
                return 2;
            }
        }
        output.WriteLine("使い方: binlens <コマンド> <ファイル> [引数]");
        foreach (Command c in Commands)
            output.WriteLine($"  {c.Name,-16} {c.Help}");
        return 2;
    }
}
