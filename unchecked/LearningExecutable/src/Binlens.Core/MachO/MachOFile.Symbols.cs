// 第40章 シンボル表と依存ライブラリ
namespace Binlens.Core.MachO;

public sealed record MachOSymbol(string Name, byte Type, byte Section, ushort Description, ulong Value)
{
    public bool IsDebug => (Type & 0xE0) != 0;
    public bool IsUndefined => !IsDebug && (Type & 0x0E) == 0;
    public bool IsExternal => (Type & 1) != 0;
    /// <summary>未定義シンボルが、何番目の依存ライブラリにあるか（1から数える）。</summary>
    public int LibraryOrdinal => Description >> 8;
}
public sealed record MachOSymbolTable(Node Node, IReadOnlyList<MachOSymbol> Items);
public sealed record MachODylibList(Node Node, IReadOnlyList<string> Names, string? OwnName);

public sealed partial class MachOFile
{
    public MachODylibList Dylibs => field ??= ReadDylibs();
    public MachOSymbolTable? Symbols => field ??= ReadSymbols();

    private MachODylibList ReadDylibs()
    {
        var root = new Node("依存ライブラリ", 0, 0);
        var names = new List<string>();
        string? own = null;
        // 番号は、これらのコマンドが現れた順につく。種類が違っても通し番号になる。
        foreach (LoadCommand command in CommandsOf(LcIdDylib, LcLoadDylib, 0x80000018, 0x8000001F, 0x20, 0x80000023))
        {
            if (OpenCommand(command, 24) is not { } r) continue;
            uint nameOffset = r.U32("name.offset", _ => "（このコマンドの先頭からの相対）");
            r.U32("timestamp");
            r.U32("current_version", Version);
            r.U32("compatibility_version", Version);
            string name = nameOffset < command.Size
                ? _view.ReadCString(command.Offset + nameOffset, "ライブラリ名", (int)(command.Size - nameOffset)) ?? "" : "";
            if (command.Kind == LcIdDylib) own = name;
            else names.Add(name);
            r.Node.Value = command.Kind == LcIdDylib ? $"（自分の名前）{name}" : $"{names.Count}番 {name}";
            root.Add(r.Node);
        }
        return new MachODylibList(root, names, own);

        static string Version(ulong v) => $"{v >> 16}.{v >> 8 & 0xFF}.{v & 0xFF}";
    }

    /// <summary>ライブラリの番号を名前にする。0以下の特別な値にも意味がある。</summary>
    private string LibraryName(int ordinal) => ordinal switch
    {
        0 => "自分自身",
        -1 or 0xFF => "メインの実行ファイル",
        -2 or 0xFE => "全ライブラリから探す",
        _ => Dylibs.Names.ElementAtOrDefault(ordinal - 1) ?? $"（範囲外の番号 {ordinal}）",
    };

    private MachOSymbolTable? ReadSymbols()
    {
        if (CommandsOf(LcSymtab).FirstOrDefault() is not { } command || OpenCommand(command, 24) is not { } r) return null;
        uint symbolOffset = r.U32("symoff", _ => "（ファイルオフセット）");
        uint count = r.U32("nsyms");
        uint stringOffset = r.U32("stroff", _ => "（ファイルオフセット）");
        uint stringSize = r.U32("strsize");
        var items = new List<MachOSymbol>();
        if (!_view.TryGet(symbolOffset, count * 16L, "シンボル表", out _)) return null;
        for (uint i = 0; i < count; i++)
        {
            if (StructReader.Open(_view, symbolOffset + i * 16L, 16, $"[{i}]") is not { } s) break;
            string name = "";
            s.U32("n_strx", v => name = v < stringSize ? _view.ReadCString(stringOffset + (long)v, "シンボル名") ?? "" : "");
            byte type = s.U8("n_type");
            byte section = s.U8("n_sect");
            ushort description = s.U16("n_desc");
            ulong value = s.U64("n_value");
            var symbol = new MachOSymbol(name, type, section, description, value);
            s.Node.Value = symbol.IsDebug ? $"デバッグ用（0x{type:X2}） {name}"
                : symbol.IsUndefined ? $"未定義 {name} ← {LibraryName(symbol.LibraryOrdinal)}"
                : $"定義   0x{value:X} {(symbol.IsExternal ? "外部" : "内部")} {name}";
            r.Node.Add(s.Node);
            items.Add(symbol);
        }
        return new MachOSymbolTable(r.Node, items);
    }
}
