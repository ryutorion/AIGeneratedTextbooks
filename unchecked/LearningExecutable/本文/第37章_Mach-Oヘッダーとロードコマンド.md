# 第37章 Mach-Oヘッダーとロードコマンド

## この章の問い

Mach-Oファイルは、どんな構成になっているのでしょうか。

**小さなヘッダーの後ろに、「ロードコマンド」という命令書が並ぶ**構成です。「ここをメモリに載せよ」「このライブラリを読め」「シンボル表はここだ」といった情報が、すべて同じ形の命令で表されます。

Mach-O（マークオー、マッコなどと読まれます）は、macOSやiOSの形式です。本書では、現在の主流である**arm64だけ**を扱います。

> `samples/macho/`のファイルは、Windows上のclangとLLVMのリンカーで作りました。Appleのリンカーが作るファイルとは、細部が異なることがあります。また、macOSで実行して確かめてはいません。

## 手で読む

`samples/macho/main`の0から

```text
00000000  CF FA ED FE 0C 00 00 01  00 00 00 00 02 00 00 00  ................
00000010  12 00 00 00 88 04 00 00  85 00 20 00 00 00 00 00  .......... .....
00000020  19 00 00 00 48 00 00 00  5F 5F 50 41 47 45 5A 45  ....H...__PAGEZE
00000030  52 4F 00 00 00 00 00 00  00 00 00 00 00 00 00 00  RO..............
00000040  00 00 00 00 01 00 00 00  00 00 00 00 00 00 00 00  ................
00000050  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00  ................
00000060  00 00 00 00 00 00 00 00                           ........
```

最初の32バイトがヘッダーです。

| 位置 | 値 | 意味 |
|---|---|---|
| `0x00` | `0xFEEDFACF` | 印。`CF FA ED FE`と並ぶ |
| `0x04` | `0x0100000C` | arm64 |
| `0x0C` | 2 | 実行ファイル |
| `0x10` | `0x12` = 18 | ロードコマンドの個数 |
| `0x14` | `0x488` | ロードコマンド全体のサイズ |

`0x20`からが1つ目のロードコマンドです。種類が`0x19`、サイズが`0x48`です。次のコマンドは`0x20 + 0x48 = 0x68`にあります。中身を知らなくても、**サイズだけで次へ進めます**。

## 仕様を読む

### ヘッダー

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `magic` | 印。64ビットは`0xFEEDFACF` |
| 0x04 | 4 | `cputype` | CPU。arm64は`0x0100000C` |
| 0x08 | 4 | `cpusubtype` | CPUの詳しい種類 |
| 0x0C | 4 | `filetype` | ファイルの種類 |
| 0x10 | 4 | `ncmds` | ロードコマンドの個数 |
| 0x14 | 4 | `sizeofcmds` | ロードコマンド全体のサイズ |
| 0x18 | 4 | `flags` | 性質のビット |
| 0x1C | 4 | `reserved` | 予約 |

印の`0xFEEDFACF`には、エンディアンの手がかりも含まれます。リトルエンディアンで`CF FA ED FE`と並ぶので、逆の並びならビッグエンディアンです。現在のAppleの環境はリトルエンディアンだけなので、本書もそれだけに対応します。

### ファイルの種類

| 値 | 名前 | 意味 |
|---|---|---|
| 1 | `MH_OBJECT` | `.o`ファイル |
| 2 | `MH_EXECUTE` | 実行ファイル |
| 6 | `MH_DYLIB` | 動的ライブラリ |
| 8 | `MH_BUNDLE` | 実行中に読み込むプラグイン |

PEやELFと違い、**実行ファイルとライブラリが、この値だけではっきり区別できます**。

### ロードコマンド

すべてのコマンドは、同じ8バイトで始まります。

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cmd` | 種類 |
| 0x04 | 4 | `cmdsize` | このコマンド全体のサイズ。64ビット版では8の倍数 |

| 種類 | 名前 | 本書の章 |
|---|---|---|
| `0x19` | `LC_SEGMENT_64` | 38 |
| `0x0C` | `LC_LOAD_DYLIB` | 40 |
| `0x02` | `LC_SYMTAB` | 40 |
| `0x80000022` | `LC_DYLD_INFO_ONLY` | 42 |
| `0x80000034` | `LC_DYLD_CHAINED_FIXUPS` | 43 |
| `0x80000033` | `LC_DYLD_EXPORTS_TRIE` | 44 |
| `0x1D` | `LC_CODE_SIGNATURE` | 45 |
| `0x80000028` | `LC_MAIN` | この章の演習 |

`0x80000000`のビットは「動的リンカー**dyld**が理解できなければ、読み込みを中止せよ」という印です。このビットがない未知のコマンドは、読み飛ばしてかまいません。

### 3形式の拡張のしかた

- PE：固定の目録（データディレクトリ）に、番号を割り当てる。
- ELF：表の種類に、新しい番号を足す。
- Mach-O：新しいコマンドを足す。サイズがあるので、知らないものは飛ばせる。

## 実装する

**`src/Binlens.Core/MachO/MachOFile.cs`**

```csharp
// 第37章 Mach-Oファイルの入口：ヘッダーとロードコマンド
namespace Binlens.Core.MachO;

public sealed record LoadCommand(uint Kind, long Offset, uint Size, Node Node);
public sealed record MachOHeader(Node Node, uint CpuType, uint CpuSubtype, uint FileType, uint Flags,
    IReadOnlyList<LoadCommand> Commands);

/// <summary>Mach-Oファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class MachOFile
{
    public const uint LcSymtab = 2, LcLoadDylib = 0xC, LcIdDylib = 0xD, LcSegment64 = 0x19,
        LcCodeSignature = 0x1D, LcDyldInfo = 0x22, LcDyldInfoOnly = 0x80000022,
        LcDyldExportsTrie = 0x80000033, LcDyldChainedFixups = 0x80000034;

    private static readonly Func<ulong, string> CommandName = Names.Of(
        (LcSymtab, "LC_SYMTAB"), (0xB, "LC_DYSYMTAB"), (LcLoadDylib, "LC_LOAD_DYLIB"),
        (LcIdDylib, "LC_ID_DYLIB"), (0xE, "LC_LOAD_DYLINKER"), (LcSegment64, "LC_SEGMENT_64"),
        (0x1B, "LC_UUID"), (LcCodeSignature, "LC_CODE_SIGNATURE"), (LcDyldInfo, "LC_DYLD_INFO"),
        (0x26, "LC_FUNCTION_STARTS"), (0x29, "LC_DATA_IN_CODE"), (0x2A, "LC_SOURCE_VERSION"),
        (0x32, "LC_BUILD_VERSION"), (0x80000018, "LC_LOAD_WEAK_DYLIB"), (0x8000001C, "LC_RPATH"),
        (0x8000001F, "LC_REEXPORT_DYLIB"), (LcDyldInfoOnly, "LC_DYLD_INFO_ONLY"), (0x80000028, "LC_MAIN"),
        (LcDyldExportsTrie, "LC_DYLD_EXPORTS_TRIE"), (LcDyldChainedFixups, "LC_DYLD_CHAINED_FIXUPS"));

    public static readonly Func<ulong, string> CpuName = Names.Of((0x0100000C, "ARM64"), (0x01000007, "X86_64"));
    public static readonly Func<ulong, string> FileTypeName = Names.Of(
        (1, "MH_OBJECT"), (2, "MH_EXECUTE"), (6, "MH_DYLIB"), (7, "MH_DYLINKER"), (8, "MH_BUNDLE"), (10, "MH_DSYM"));
    private static readonly Func<ulong, string> HeaderFlags = Names.Flags(
        (0x1, "NOUNDEFS"), (0x4, "DYLDLINK"), (0x80, "TWOLEVEL"), (0x2000, "SUBSECTIONS_VIA_SYMBOLS"),
        (0x8000, "WEAK_DEFINES"), (0x10000, "BINDS_TO_WEAK"), (0x100000, "NO_REEXPORTED_DYLIBS"),
        (0x200000, "PIE"), (0x800000, "HAS_TLV_DESCRIPTORS"));

    private readonly ByteView _view;

    public MachOFile(ReadOnlyMemory<byte> data) =>
        _view = new ByteView(data, Endian.Little, Diagnostics);

    /// <summary>Universal Binaryの中の1つを、ファイル全体での位置を保ったまま開く。</summary>
    public MachOFile(ByteView slice)
    {
        Diagnostics = slice.Diagnostics;
        _view = slice.With(Endian.Little);
    }

    public Diagnostics Diagnostics { get; } = new();
    public MachOHeader? Header => field ??= ReadHeader();

    private MachOHeader? ReadHeader()
    {
        if (StructReader.Open(_view, 0, 32, "Mach-Oヘッダー") is not { } r) return null;
        uint magic = r.U32("magic", v => v == 0xFEEDFACF ? "MH_MAGIC_64" : "");
        if (magic != 0xFEEDFACF)
        {
            _view.Report(0, "magic", $"0x{magic:X8}は、対応している64ビットのリトルエンディアン形式ではありません");
            return null;
        }
        uint cpu = r.U32("cputype", CpuName);
        uint subtype = r.U32("cpusubtype");
        uint type = r.U32("filetype", FileTypeName);
        uint count = r.U32("ncmds");
        uint total = r.U32("sizeofcmds");
        uint flags = r.U32("flags", HeaderFlags);
        r.U32("reserved");

        var commands = new List<LoadCommand>();
        long at = 32, end = 32L + total;
        for (uint i = 0; i < count; i++)
        {
            if (end - at < 8 || StructReader.Open(_view, at, 8, $"[{i}]") is not { } c)
            {
                _view.Report(at, "ロードコマンド", $"{count}個のはずが、{i}個目で領域が尽きました");
                break;
            }
            uint kind = c.U32("cmd", CommandName);
            uint size = c.U32("cmdsize");
            // cmdsizeが0だと永久に進まない。8未満と8の倍数でない値も不正。
            if (size < 8 || size % 8 != 0 || size > end - at || !_view.Contains(at, size))
            {
                _view.Report(at, "cmdsize", $"0x{size:X}は不正な値です");
                break;
            }
            var node = new Node($"[{i}]", _view.Origin + at, size, CommandName(kind));
            foreach (Node field in c.Node.Children) node.Add(field);
            r.Node.Add(node);
            commands.Add(new LoadCommand(kind, at, size, node));
            at += size;
        }
        return new MachOHeader(r.Node, cpu, subtype, type, flags, commands);
    }

    private IEnumerable<LoadCommand> CommandsOf(params uint[] kinds) =>
        Header?.Commands.Where(c => kinds.Contains(c.Kind)) ?? [];

    /// <summary>ロードコマンドの本体を、cmdとcmdsizeを読み終えた状態で開く。</summary>
    private StructReader? OpenCommand(LoadCommand command, int minimum)
    {
        if (command.Size < minimum)
        {
            _view.Report(command.Offset, CommandName(command.Kind), $"{minimum}バイト必要ですが、{command.Size}バイトしかありません");
            return null;
        }
        StructReader? r = StructReader.Open(_view, command.Offset, command.Size, CommandName(command.Kind));
        r?.U32("cmd", CommandName);
        r?.U32("cmdsize");
        return r;
    }
}
```

`cmdsize`の検査が大切です。0を許すと、同じ場所を永遠に読み続けます。

`OpenCommand`は、以後の章が使う共通の入口です。`ByteView`を受け取るコンストラクターは、第39章で使います。

**`src/Binlens.Cli/MachOCommand.cs`**

```csharp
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
```

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -56,4 +56,5 @@
         new("elf plt", "PLTとGOT", ElfCommand.Of(f => f.Plt)),
         new("elf kind", "PIEか共有ライブラリか", ElfCommand.Of(f => f.Kind.Node)),
+        new("macho commands", "ヘッダーとロードコマンド", MachOCommand.Of(f => f.Header?.Node)),
     ];
 
```

## 確かめる

```text
> binlens macho commands samples/macho/main --depth 1
00000000     20  Mach-Oヘッダー
00000000      4    magic = 0xFEEDFACF MH_MAGIC_64
00000004      4    cputype = 0x100000C ARM64
00000008      4    cpusubtype = 0x0
0000000C      4    filetype = 0x2 MH_EXECUTE
00000010      4    ncmds = 0x12 (18)
00000014      4    sizeofcmds = 0x488 (1160)
00000018      4    flags = 0x200085 NOUNDEFS | DYLDLINK | TWOLEVEL | PIE
0000001C      4    reserved = 0x0
00000020     48    [0] = LC_SEGMENT_64
00000068    138    [1] = LC_SEGMENT_64
000001A0     98    [2] = LC_SEGMENT_64
00000238     98    [3] = LC_SEGMENT_64
000002D0     48    [4] = LC_SEGMENT_64
00000318     10    [5] = LC_DYLD_CHAINED_FIXUPS
00000328     10    [6] = LC_DYLD_EXPORTS_TRIE
00000338     18    [7] = LC_SYMTAB
00000350     50    [8] = LC_DYSYMTAB
000003A0     20    [9] = LC_LOAD_DYLINKER
000003C0     18    [10] = LC_UUID
000003D8     20    [11] = LC_BUILD_VERSION
000003F8     18    [12] = LC_MAIN
00000410     30    [13] = LC_LOAD_DYLIB
00000440     38    [14] = LC_LOAD_DYLIB
00000478     10    [15] = LC_FUNCTION_STARTS
00000488     10    [16] = LC_DATA_IN_CODE
00000498     10    [17] = LC_CODE_SIGNATURE
```

```text
> llvm-objdump --macho --private-headers samples/macho/main
      magic cputype cpusubtype  caps    filetype ncmds sizeofcmds      flags
MH_MAGIC_64   ARM64        ALL  0x00     EXECUTE    18       1160   NOUNDEFS DYLDLINK TWOLEVEL PIE
      cmd LC_SEGMENT_64
      cmd LC_SEGMENT_64
      cmd LC_SEGMENT_64
      cmd LC_SEGMENT_64
      cmd LC_SEGMENT_64
      cmd LC_DYLD_CHAINED_FIXUPS
      cmd LC_DYLD_EXPORTS_TRIE
     cmd LC_SYMTAB
            cmd LC_DYSYMTAB
          cmd LC_LOAD_DYLINKER
     cmd LC_UUID
       cmd LC_BUILD_VERSION
       cmd LC_MAIN
          cmd LC_LOAD_DYLIB
          cmd LC_LOAD_DYLIB
      cmd LC_FUNCTION_STARTS
      cmd LC_DATA_IN_CODE
      cmd LC_CODE_SIGNATURE
```

（出力は抜粋）

18個のコマンドが、同じ順に並んでいます。

**`src/Binlens.Tests/MachOHeaderTests.cs`**

```csharp
// 第37章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOHeaderTests
{
    private static readonly byte[] Main = SampleFiles.Read("macho/main");

    [Fact]
    public void ロードコマンドはちょうどsizeofcmdsで終わる()
    {
        MachOHeader h = new MachOFile(Main).Header!;
        LoadCommand last = h.Commands[^1];
        Assert.Equal(32 + BitConverter.ToUInt32(Main, 20), last.Offset + last.Size);
    }

    [Theory]
    [InlineData(0)] // 進まない
    [InlineData(4)]
    [InlineData(0x7FFFFFF8)]
    public void 不正なcmdsizeで止まる(int size)
    {
        var file = new MachOFile(SampleFiles.Patch(Main, 32 + 4, BitConverter.GetBytes(size)));
        Assert.Empty(file.Header!.Commands);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 124、失敗: 0、スキップ: 0
```

## 壊してみる

1つ目の`cmdsize`を0にします。**予想**：先へ進めないので、診断を出して打ち切ります。以後のコマンドは1つも読めません。

```powershell
.\samples\patch.ps1 samples/macho/main 0x24 "00 00 00 00"
```

元の値は`48 00 00 00`です。

```text
> binlens macho commands patched.bin --depth 1
00000000     20  Mach-Oヘッダー
00000000      4    magic = 0xFEEDFACF MH_MAGIC_64
00000004      4    cputype = 0x100000C ARM64
00000008      4    cpusubtype = 0x0
0000000C      4    filetype = 0x2 MH_EXECUTE
00000010      4    ncmds = 0x12 (18)
00000014      4    sizeofcmds = 0x488 (1160)
00000018      4    flags = 0x200085 NOUNDEFS | DYLDLINK | TWOLEVEL | PIE
0000001C      4    reserved = 0x0
診断 [0x20] cmdsize: 0x0は不正な値です
```

## まとめ

- Mach-Oは、ヘッダーとロードコマンドの並びで始まります。
- コマンドは必ず種類とサイズを持つので、知らないものを飛ばせます。
- `filetype`で、実行ファイルとライブラリを区別できます。

## 演習

1. **基本**：`main`のロードコマンドの領域は、ファイルの何バイト目で終わりますか。
2. **応用**：`LC_MAIN`の中身を`binlens read`で読み、開始位置のファイルオフセットを求めてください。コマンドの8バイトのあとに、8バイトの`entryoff`があります。
3. **発展**：未知のコマンドに`0x80000000`のビットが立っているかどうかで、dyldの動作が変わります。この区別が必要な理由を説明してください。

<details>
<summary>解答例</summary>

1. `0x20 + 0x488 = 0x4A8`です。
2. `macho commands`で`LC_MAIN`の位置を調べ、8を足した場所を`u64`で読みます。`binlens read samples/macho/main 0x400 u64:entryoff`の結果は`0x4C8`で、`_main`の位置と一致します。
3. 無視しても安全な情報（デバッグ用など）と、無視すると正しく動かない情報（書き換えの一覧など）があるからです。後者を黙って無視すると、壊れた状態で動き始めてしまいます。

</details>

## 次の章へ

最初の5つのコマンドは、すべて`LC_SEGMENT_64`でした。メモリに載せる範囲を指示する、この命令を読みます。

## 参照した情報源

- Apple `mach-o/loader.h`（`mach_header_64`、`load_command`） https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/loader.h
- Apple「Mach-O Programming Topics」 https://developer.apple.com/library/archive/documentation/DeveloperTools/Conceptual/MachOTopics/0-Introduction/introduction.html
