# 第27章 ELFヘッダー

## この章の問い

ELFファイルは、何から読み始めればよいのでしょうか。

**先頭の64バイト**です。PEのように`e_lfanew`をたどる必要はありません。最初の16バイトに、残りをどう読めばよいかが書かれています。

ELFは**Executable and Linkable Format**の略で、Linuxや多くのUnix系OSが使います。第5部では、LinuxのGCCで作った`samples/elf/`のファイルを読みます。

## 手で読む

`samples/elf/main`の0から

```text
00000000  7F 45 4C 46 02 01 01 00  00 00 00 00 00 00 00 00  .ELF............
00000010  03 00 3E 00 01 00 00 00  80 10 00 00 00 00 00 00  ..>.............
00000020  40 00 00 00 00 00 00 00  00 3A 00 00 00 00 00 00  @........:......
00000030  00 00 00 00 40 00 38 00  0D 00 40 00 25 00 24 00  ....@.8...@.%.$.
```

最初の16バイトを**e_ident**と呼びます。

| 位置 | 値 | 意味 |
|---|---|---|
| `0x00` | `7F 45 4C 46` | 印。`7F`のあとに`ELF` |
| `0x04` | `02` | 64ビット |
| `0x05` | `01` | リトルエンディアン |
| `0x06` | `01` | 版 |

続きを読みます。

- `0x18`の`80 10 00 …`は`0x1080`、最初に実行する場所です。
- `0x20`の`40 00 …`は`0x40`、プログラムヘッダーの位置です。
- `0x28`の`00 3A …`は`0x3A00`、セクションヘッダーの位置です。

では、エンディアンの値が2のファイルはどうでしょうか。

`samples/elf/libadd-be.so`の0から

```text
00000000  7F 45 4C 46 02 02 01 00  00 00 00 00 00 00 00 00  .ELF............
00000010  00 03 00 B7 00 00 00 01  00 00 00 00 00 00 00 00  ................
00000020  00 00 00 00 00 00 00 40  00 00 00 00 00 01 04 10  .......@........
00000030  00 00 00 00 00 40 00 38  00 07 00 40 00 13 00 12  .....@.8...@....
```

`0x20`からの8バイトは`00 00 00 00 00 00 00 40`です。並びが逆ですが、値は同じ`0x40`です。

## 仕様を読む

### e_identの工夫

エンディアンを知る前に読む必要があるので、`e_ident`はすべて1バイトの値でできています。1バイトなら、エンディアンの影響を受けません。

### フィールド

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `EI_MAG` | 印 |
| 0x04 | 1 | `EI_CLASS` | 1が32ビット、2が64ビット |
| 0x05 | 1 | `EI_DATA` | 1がリトルエンディアン、2がビッグエンディアン |
| 0x06 | 1 | `EI_VERSION` | 版。1 |
| 0x07 | 1 | `EI_OSABI` | OS固有の拡張。0は一般的なSystem V |
| 0x08 | 1 | `EI_ABIVERSION` | 上の版 |
| 0x09 | 7 | `EI_PAD` | 予約。0 |
| 0x10 | 2 | `e_type` | ファイルの種類 |
| 0x12 | 2 | `e_machine` | CPU。x64は62、AArch64は183 |
| 0x14 | 4 | `e_version` | 版。1 |
| 0x18 | 8 | `e_entry` | 最初に実行する場所（**仮想アドレス**） |
| 0x20 | 8 | `e_phoff` | プログラムヘッダーの位置（ファイルオフセット） |
| 0x28 | 8 | `e_shoff` | セクションヘッダーの位置（ファイルオフセット） |
| 0x30 | 4 | `e_flags` | CPU固有のフラグ |
| 0x34 | 2 | `e_ehsize` | このヘッダーのサイズ |
| 0x36 | 2 | `e_phentsize` | プログラムヘッダー1件のサイズ |
| 0x38 | 2 | `e_phnum` | プログラムヘッダーの個数 |
| 0x3A | 2 | `e_shentsize` | セクションヘッダー1件のサイズ |
| 0x3C | 2 | `e_shnum` | セクションヘッダーの個数 |
| 0x3E | 2 | `e_shstrndx` | セクション名の入ったセクションの番号 |

カーネルと動的ローダーは、`e_ident`、`e_type`、`e_machine`、`e_entry`と、プログラムヘッダーの3項目を読みます。**セクションの4項目は、実行時には使われません**。理由は第29章で説明します。

32ビット版では、`e_entry`、`e_phoff`、`e_shoff`が4バイトになり、全体で52バイトです。

### ファイルの種類

| 値 | 名前 | 例 |
|---|---|---|
| 1 | `ET_REL` | `.o`ファイル |
| 2 | `ET_EXEC` | 置き場所が固定の実行ファイル |
| 3 | `ET_DYN` | 共有ライブラリ、**そして現代の多くの実行ファイル** |
| 4 | `ET_CORE` | 異常終了時の記録 |

`main`は実行ファイルなのに`ET_DYN`です。なぜそうなるかは、第36章で扱います。

### PEとの比較

| | PE | ELF |
|---|---|---|
| 入口 | `MZ`→`e_lfanew`→`PE` | 先頭がそのままヘッダー |
| エンディアン | リトルのみ | 両方 |
| 32/64ビットの区別 | オプショナルヘッダーの`Magic` | 5バイト目 |
| 位置の基準 | RVA | 仮想アドレス |

ELFには`ImageBase`がありません。`ET_DYN`では、仮想アドレスが0付近から始まり、実際の置き場所の先頭を足して使います。RVAとよく似た使い方になります。

## 実装する

**`src/Binlens.Core/Elf/ElfFile.cs`**

```csharp
// 第27章 ELFファイルの入口：ELFヘッダー
namespace Binlens.Core.Elf;

public sealed record ElfHeader(Node Node, bool Is64, ushort Type, ushort Machine, ulong Entry,
    ulong SegmentTable, ulong SectionTable, ushort SegmentEntrySize, ushort SegmentCount,
    ushort SectionEntrySize, ushort SectionCount, ushort SectionNameIndex);

/// <summary>ELFファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class ElfFile
{
    public const ushort MachineX86 = 3, MachineX64 = 62, MachineArm64 = 183;

    public static readonly Func<ulong, string> MachineName = Names.Of(
        (MachineX86, "x86"), (MachineX64, "x64"), (MachineArm64, "AArch64"), (243, "RISC-V"));

    private static readonly Func<ulong, string> TypeName = Names.Of(
        (1, "ET_REL"), (2, "ET_EXEC"), (3, "ET_DYN"), (4, "ET_CORE"));

    private readonly ByteView _view;

    public ElfFile(ReadOnlyMemory<byte> data)
    {
        // e_ident[5]がエンディアンを決める。1バイトずつ並んだe_identは、どちらでも同じに読める。
        bool big = data.Length > 5 && data.Span[5] == 2;
        _view = new ByteView(data, big ? Endian.Big : Endian.Little, Diagnostics);
    }

    public Diagnostics Diagnostics { get; } = new();
    public ElfHeader? Header => field ??= ReadHeader();

    private ElfHeader? ReadHeader()
    {
        if (_view.ReadUInt(4, 1, "EI_CLASS") is not { } kind) return null;
        bool is64 = kind == 2;
        if (StructReader.Open(_view, 0, is64 ? 64 : 52, "ELFヘッダー") is not { } r) return null;
        bool valid = false;
        r.Bytes("EI_MAG", 4, b => (valid = b is [0x7F, (byte)'E', (byte)'L', (byte)'F'])
            ? "7F \"ELF\"" : "不正なマジック");
        r.U8("EI_CLASS", Names.Of((1, "32ビット"), (2, "64ビット")));
        byte data = r.U8("EI_DATA", Names.Of((1, "リトルエンディアン"), (2, "ビッグエンディアン")));
        r.U8("EI_VERSION");
        r.U8("EI_OSABI", Names.Of((0, "System V"), (3, "GNU/Linux")));
        r.U8("EI_ABIVERSION");
        r.Bytes("EI_PAD", 7);
        if (!valid || kind is not (1 or 2) || data is not (1 or 2))
        {
            _view.Report(0, "e_ident", "マジック、クラス、エンディアンのどれかが不正です");
            return null;
        }
        ushort type = r.U16("e_type", TypeName);
        ushort machine = r.U16("e_machine", MachineName);
        r.U32("e_version");
        ulong entry = r.Native("e_entry", is64, _ => "（仮想アドレス）");
        ulong phoff = r.Native("e_phoff", is64, _ => "（ファイルオフセット）");
        ulong shoff = r.Native("e_shoff", is64, _ => "（ファイルオフセット）");
        r.U32("e_flags");
        r.U16("e_ehsize");
        ushort phentsize = r.U16("e_phentsize");
        ushort phnum = r.U16("e_phnum");
        ushort shentsize = r.U16("e_shentsize");
        ushort shnum = r.U16("e_shnum");
        ushort shstrndx = r.U16("e_shstrndx");
        return new ElfHeader(r.Node, is64, type, machine, entry, phoff, shoff,
            phentsize, phnum, shentsize, shnum, shstrndx);
    }
}
```

第4章の`ByteView`に、エンディアンを最初に渡す設計が生きています。以後のコードは、エンディアンをまったく意識しません。

**`src/Binlens.Cli/ElfCommand.cs`**

```csharp
// 第27章 elfで始まるコマンドの共通部分
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Cli;

public static class ElfCommand
{
    public static Func<CommandArgs, TextWriter, int> Of(Func<ElfFile, Node?> read) => (args, output) =>
    {
        var file = new ElfFile(args.ReadFile());
        return NodePrinter.Write(read(file), file.Diagnostics, args, output);
    };
}
```

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -45,4 +45,5 @@
         new("pe metadata", "メタデータの表", PeCommand.Of(f => f.Metadata?.Node)),
         new("pe hybrid", "Arm64EC / Arm64X", PeCommand.Of(f => f.Hybrid)),
+        new("elf header", "ELFヘッダー", ElfCommand.Of(f => f.Header?.Node)),
     ];
 
```

## 確かめる

```text
> binlens elf header samples/elf/main
00000000     40  ELFヘッダー
00000000      4    EI_MAG = 7F "ELF"
00000004      1    EI_CLASS = 0x2 64ビット
00000005      1    EI_DATA = 0x1 リトルエンディアン
00000006      1    EI_VERSION = 0x1
00000007      1    EI_OSABI = 0x0 System V
00000008      1    EI_ABIVERSION = 0x0
00000009      7    EI_PAD = 00000000000000
00000010      2    e_type = 0x3 ET_DYN
00000012      2    e_machine = 0x3E x64
00000014      4    e_version = 0x1
00000018      8    e_entry = 0x1080 （仮想アドレス）
00000020      8    e_phoff = 0x40 （ファイルオフセット）
00000028      8    e_shoff = 0x3A00 （ファイルオフセット）
00000030      4    e_flags = 0x0
00000034      2    e_ehsize = 0x40 (64)
00000036      2    e_phentsize = 0x38 (56)
00000038      2    e_phnum = 0xD (13)
0000003A      2    e_shentsize = 0x40 (64)
0000003C      2    e_shnum = 0x25 (37)
0000003E      2    e_shstrndx = 0x24 (36)
```

```text
> wsl readelf -hW samples/elf/main
ELF Header:
  Magic:   7f 45 4c 46 02 01 01 00 00 00 00 00 00 00 00 00
  Class:                             ELF64
  Data:                              2's complement, little endian
  Version:                           1 (current)
  OS/ABI:                            UNIX - System V
  ABI Version:                       0
  Type:                              DYN (Position-Independent Executable file)
  Machine:                           Advanced Micro Devices X86-64
  Version:                           0x1
  Entry point address:               0x1080
  Start of program headers:          64 (bytes into file)
  Start of section headers:          14848 (bytes into file)
  Flags:                             0x0
  Size of this header:               64 (bytes)
  Size of program headers:           56 (bytes)
  Number of program headers:         13
  Size of section headers:           64 (bytes)
  Number of section headers:         37
  Section header string table index: 36
```

`readelf`は、オフセットを10進数で表示します。`14848`は`0x3A00`です。

```text
> binlens elf header samples/elf/libadd-be.so
00000005      1    EI_DATA = 0x2 ビッグエンディアン
00000010      2    e_type = 0x3 ET_DYN
00000012      2    e_machine = 0xB7 AArch64
00000020      8    e_phoff = 0x40 （ファイルオフセット）
00000028      8    e_shoff = 0x10410 （ファイルオフセット）
```

（出力は抜粋）

**`src/Binlens.Tests/ElfHeaderTests.cs`**

```csharp
// 第27章
using System.Reflection;
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfHeaderTests
{
    [Theory]
    [InlineData("elf/main", true, ElfFile.MachineX64)]
    [InlineData("elf/libadd-32.so", false, ElfFile.MachineX86)]
    [InlineData("elf/libadd-be.so", true, ElfFile.MachineArm64)] // ビッグエンディアン
    public void クラスとエンディアンの違いを吸収する(string path, bool is64, ushort machine)
    {
        ElfHeader h = new ElfFile(SampleFiles.Read(path)).Header!;
        Assert.Equal((is64, machine), (h.Is64, h.Machine));
    }

    /// <summary>形式ごとの層が互いに参照していないことを、型の使われ方から確かめる。</summary>
    [Fact]
    public void 形式の層は互いに依存しない()
    {
        const BindingFlags all = BindingFlags.Public | BindingFlags.NonPublic
            | BindingFlags.Static | BindingFlags.Instance | BindingFlags.DeclaredOnly;
        string[] layers = ["Binlens.Core.Pe", "Binlens.Core.Elf", "Binlens.Core.MachO"];
        foreach (Type type in typeof(ByteView).Assembly.GetTypes().Where(t => layers.Contains(t.Namespace)))
        {
            var used = type.GetMethods(all).Cast<MethodBase>().Concat(type.GetConstructors(all))
                .SelectMany(m => m.GetParameters().Select(p => p.ParameterType)
                    .Concat(m.GetMethodBody()?.LocalVariables.Select(v => v.LocalType) ?? []))
                .Concat(type.GetMethods(all).Select(m => m.ReturnType))
                .Concat(type.GetFields(all).Select(f => f.FieldType))
                .SelectMany(t => t.IsGenericType ? t.GetGenericArguments().Append(t) : [t]);
            Assert.DoesNotContain(used, u => layers.Contains(u.Namespace) && u.Namespace != type.Namespace);
        }
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 84、失敗: 0、スキップ: 0
```

## 壊してみる

エンディアンの1バイトを`01`から`02`に変えます。**予想**：印は読めますが、2バイト以上のフィールドがすべて逆順に読まれ、大きな値になります。

```powershell
.\samples\patch.ps1 samples/elf/main 0x05 "02"
```

元の値は`01`です。

```text
> binlens elf header patched.bin
00000000      4    EI_MAG = 7F "ELF"
00000004      1    EI_CLASS = 0x2 64ビット
00000005      1    EI_DATA = 0x2 ビッグエンディアン
00000006      1    EI_VERSION = 0x1
00000007      1    EI_OSABI = 0x0 System V
00000008      1    EI_ABIVERSION = 0x0
00000009      7    EI_PAD = 00000000000000
00000010      2    e_type = 0x300 （未知の値）
00000012      2    e_machine = 0x3E00 （未知の値）
00000018      8    e_entry = 0x8010000000000000 （仮想アドレス）
00000020      8    e_phoff = 0x4000000000000000 （ファイルオフセット）
00000038      2    e_phnum = 0xD00 (3328)
```

（出力は抜粋）

`e_type`の`0x300`は`0x0003`の逆です。1バイトの`EI_`の項目だけが無事でした。

## まとめ

- ELFは、先頭の16バイトで読み方が決まります。
- エンディアンは、リトルとビッグの両方がありえます。
- 位置は仮想アドレスで表します。PEのRVAに近いものです。

## 演習

1. **基本**：`samples/elf/libadd-32.so`の`e_phoff`は、いくつですか。64ビット版と違う理由も答えてください。
2. **応用**：`e_phoff`と`e_phentsize`と`e_phnum`から、`main`のプログラムヘッダーの終わりの位置を求めてください。
3. **発展**：`e_ident`の7バイトの予約は、何のためにあると考えられますか。

<details>
<summary>解答例</summary>

1. 52（`0x34`）です。ヘッダーが52バイトだからです。
2. `0x40 + 56 × 13 = 0x318`です。
3. 将来の拡張のためです。`EI_ABIVERSION`も、もとは予約の一部でした。

</details>

## 次の章へ

ヘッダーは、2つの表の位置を示していました。まず、実行に欠かせないほうの表、プログラムヘッダーを読みます。

## 参照した情報源

- System V gABI「ELF Header」 https://refspecs.linuxfoundation.org/elf/gabi4+/ch4.eheader.html
- `elf(5)` https://man7.org/linux/man-pages/man5/elf.5.html
