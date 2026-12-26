# 第34章 ELFの再配置

## この章の問い

リンク後に、どこをどう書き換えるのでしょうか。

**再配置**（relocation）の表が、「場所、種類、シンボル、加算値」の4つを1件ずつ指示します。PEでは「インポート」と「ベース再配置」に分かれていた仕事を、ELFではこの1種類の表が担います。

## 手で読む

`main`の`DT_RELA`は`0x5A0`、1件24バイトです。

`samples/elf/main`の0x5A0から

```text
000005A0  A0 3D 00 00 00 00 00 00  08 00 00 00 00 00 00 00  .=..............
000005B0  60 11 00 00 00 00 00 00                           `.......
```

| 値 | 意味 |
|---|---|
| `0x3DA0` | 書き換える場所 |
| 8 | 種類8（`RELATIVE`）、シンボルなし |
| `0x1160` | 加算値 |

「`0x3DA0`に、`置き場所の先頭 + 0x1160`を書け」という指示です。PEのベース再配置に当たります。

次は`DT_JMPREL`の2件目です。

`samples/elf/main`の0x678から

```text
00000678  D0 3F 00 00 00 00 00 00  07 00 00 00 06 00 00 00  .?..............
00000688  00 00 00 00 00 00 00 00                           ........
```

`0x680`の8バイトは`0x0000000600000007`です。上位32ビットがシンボルの番号で6、下位32ビットが種類で7（`JUMP_SLOT`）です。シンボル6は`add`なので、「`0x3FD0`に、`add`のアドレスを書け」という意味です。PEのインポートに当たります。

## 仕様を読む

### RELAとREL

| 形式 | 1件（64ビット） | 加算値の場所 |
|---|---|---|
| `RELA` | 24バイト | 表の中 |
| `REL` | 16バイト | 書き換える場所に、もともと入っている値 |

どちらを使うかはCPUごとの慣習です。x64とAArch64は`RELA`、32ビットのx86は`REL`です。

`r_info`の分け方は、64ビット版では32ビットずつ、32ビット版ではシンボル24ビットと種類8ビットです。

### 種類

意味はCPUごとに違い、psABIという文書で決められています。`S`はシンボルのアドレス、`A`は加算値、`B`は置き場所の先頭、`P`は書き換える場所です。

| x64の種類 | 計算 | 用途 |
|---|---|---|
| `R_X86_64_64` | S + A | データの中のポインター |
| `R_X86_64_PC32` | S + A − P | 相対アドレス |
| `R_X86_64_GLOB_DAT` | S | 変数などのアドレスの枠 |
| `R_X86_64_JUMP_SLOT` | S | 関数のアドレスの枠 |
| `R_X86_64_RELATIVE` | B + A | 自分の中を指すポインター |

`.o`ファイルにはリンカー用の再配置が、実行ファイルと`.so`には動的ローダー用の再配置が入っています。種類の数は、前者のほうがずっと多くなります。

### RELR

`RELATIVE`は数が多く、1件に24バイトも使うのは無駄です。そこで生まれたのが、圧縮形式の`RELR`です。

`samples/elf/libadd-relr.so`の0x518から

```text
00000518  00 3E 00 00 00 00 00 00  03 00 00 00 00 00 00 00  .>..............
00000528  05 00 00 00 00 00 00 00                           ........
```

8バイトずつ読みます。

1. `0x3E00`：最下位ビットが0なので**アドレス**です。`0x3E00`が対象です。次の基準は`0x3E08`になります。
2. `0x3`：最下位ビットが1なので**ビットマップ**です。ビット1が立っているので、基準の`0x3E08`が対象です。1つのビットマップは63か所を表すので、次の基準は`0x3E08 + 63 × 8 = 0x4000`です。
3. `0x5`：ビット2が立っているので、`0x4000 + 8 = 0x4008`が対象です。

72バイト必要だった3件が、24バイトになりました。加算値は、`REL`と同じく、対象の場所に入っています。

## 実装する

**`src/Binlens.Core/Elf/ElfFile.Relocations.cs`**

```csharp
// 第34章 再配置
namespace Binlens.Core.Elf;

public sealed record ElfRelocation(string Table, ulong Address, uint Type, uint Symbol, string Name, long Addend);
public sealed record ElfRelocationTable(Node Node, IReadOnlyList<ElfRelocation> Items);

public sealed partial class ElfFile
{
    private static readonly Func<ulong, string> X64Relocation = Names.Of(
        (1, "R_X86_64_64"), (2, "R_X86_64_PC32"), (4, "R_X86_64_PLT32"), (5, "R_X86_64_COPY"),
        (6, "R_X86_64_GLOB_DAT"), (7, "R_X86_64_JUMP_SLOT"), (8, "R_X86_64_RELATIVE"), (10, "R_X86_64_32"),
        (16, "R_X86_64_DTPMOD64"), (18, "R_X86_64_TPOFF64"), (37, "R_X86_64_IRELATIVE"),
        (42, "R_X86_64_REX_GOTPCRELX"));
    private static readonly Func<ulong, string> Arm64Relocation = Names.Of(
        (257, "R_AARCH64_ABS64"), (258, "R_AARCH64_ABS32"), (261, "R_AARCH64_PREL32"),
        (275, "R_AARCH64_ADR_PREL_PG_HI21"), (277, "R_AARCH64_ADD_ABS_LO12_NC"), (283, "R_AARCH64_CALL26"),
        (286, "R_AARCH64_LDST64_ABS_LO12_NC"), (311, "R_AARCH64_ADR_GOT_PAGE"),
        (312, "R_AARCH64_LD64_GOT_LO12_NC"), (1025, "R_AARCH64_GLOB_DAT"), (1026, "R_AARCH64_JUMP_SLOT"),
        (1027, "R_AARCH64_RELATIVE"), (1030, "R_AARCH64_TLS_TPREL"));

    private string RelocationName(ulong type) => Header!.Machine switch
    {
        MachineX64 => X64Relocation(type),
        MachineArm64 => Arm64Relocation(type),
        _ => $"種類{type}",
    };

    public ElfRelocationTable? Relocations => field ??= ReadRelocations();

    private ElfRelocationTable? ReadRelocations()
    {
        if (Header is null) return null;
        var root = new Node("再配置", 0, 0);
        var items = new List<ElfRelocation>();
        if (Dynamic is { } d)
        {
            if (d[DtRela] is { } rela)
                ReadTable("DT_RELA", MapAddress(rela, "DT_RELA"), d[DtRelaSz] ?? 0, true, SymbolLabel);
            if (d[DtRel] is { } rel)
                ReadTable("DT_REL", MapAddress(rel, "DT_REL"), d[DtRelSz] ?? 0, false, SymbolLabel);
            if (d[DtJmpRel] is { } plt)
                ReadTable("DT_JMPREL", MapAddress(plt, "DT_JMPREL"), d[DtPltRelSz] ?? 0, d[DtPltRel] == DtRela, SymbolLabel);
            if (d[DtRelr] is { } relr) ReadRelr(relr, d[DtRelrSz] ?? 0, root, items);
        }
        else
        {
            foreach (ElfSection s in Sections?.Items ?? []) // .oファイル
            {
                if (s.Type is not (ShtRela or ShtRel)) continue;
                List<ElfSymbol>? symbols = Sections!.Items.ElementAtOrDefault((int)s.Link) is { } link
                    ? ReadSymbolSection(link, out _) : null;
                ReadTable(s.Name, ByteView.ToOffset(s.Offset), s.Size, s.Type == ShtRela, index =>
                    symbols?.ElementAtOrDefault((int)index) is not { } symbol ? "" : symbol.Type == 3
                        ? Sections.Items.ElementAtOrDefault(symbol.SectionIndex)?.Name ?? "" : symbol.Name);
            }
        }
        root.Value = $"{items.Count}か所";
        return items.Count > 0 ? new ElfRelocationTable(root, items) : null;

        void ReadTable(string title, long at, ulong size, bool withAddend, Func<uint, string> label)
        {
            bool is64 = Header.Is64;
            int entry = (is64 ? 8 : 4) * (withAddend ? 3 : 2);
            if (at < 0 || !_view.TryGet(at, ByteView.ToOffset(size), title, out _)) return;
            Node table = root.Add(new Node(title, at, (long)size, $"{size / (ulong)entry}か所"));
            for (long i = 0; i < (long)size / entry; i++)
            {
                if (StructReader.Open(_view, at + i * entry, entry, $"[{i}]") is not { } r) return;
                ulong address = r.Native("r_offset", is64);
                uint type = 0, symbol = 0;
                // 32ビット版は、種類8ビット＋シンボル24ビットに詰められている。
                r.Native("r_info", is64, v =>
                {
                    (type, symbol) = is64 ? ((uint)v, (uint)(v >> 32)) : ((uint)v & 0xFF, (uint)v >> 8);
                    return $"種類 {type}, シンボル {symbol}";
                });
                long addend = !withAddend ? 0 : is64 ? (long)r.U64("r_addend").Value : (int)r.U32("r_addend").Value;
                string name = label(symbol);
                string offset = addend == 0 ? "" : $"{(addend < 0 ? "-" : "+")} 0x{(addend < 0 ? 0 - (ulong)addend : (ulong)addend):X}";
                r.Node.Value = string.Join(' ', ((string[])[$"0x{address:X}", RelocationName(type), name, offset]).Where(t => t != ""));
                table.Add(r.Node);
                items.Add(new ElfRelocation(title, address, type, symbol, name, addend));
            }
        }
    }

    /// <summary>RELR：相対再配置だけを、アドレスとビットマップで圧縮した形式。</summary>
    private void ReadRelr(ulong address, ulong size, Node root, List<ElfRelocation> items)
    {
        bool is64 = Header!.Is64;
        int word = is64 ? 8 : 4;
        if (MapAddress(address, "DT_RELR") is not (>= 0 and var at)
            || StructReader.Open(_view, at, ByteView.ToOffset(size), "DT_RELR") is not { } r) return;
        root.Add(r.Node);
        ulong where = 0;
        while (r.Remaining >= word)
        {
            var found = new List<ulong>();
            r.Native("項目", is64, v =>
            {
                if ((v & 1) == 0) { found.Add(v); where = v + (ulong)word; return "アドレス"; }
                for (int bit = 1; bit < word * 8; bit++)
                    if ((v >> bit & 1) != 0) found.Add(where + (ulong)((bit - 1) * word));
                where += (ulong)((word * 8 - 1) * word);
                return $"ビットマップ: {string.Join(", ", found.Select(f => $"0x{f:X}"))}";
            });
            foreach (ulong f in found) items.Add(new ElfRelocation("DT_RELR", f, 0, 0, "（相対）", 0));
        }
    }
}
```

動的セクションがあれば動的ローダー用の表を、なければ`.o`とみなしてセクションから読みます。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -53,4 +53,5 @@
         new("elf lookup", "名前  ハッシュ表でシンボルを探す", ElfLookupCommand.Run),
         new("elf versions", "シンボルのバージョン", ElfCommand.Of(f => f.Versions?.Node)),
+        new("elf relocs", "再配置", ElfCommand.Of(f => f.Relocations?.Node)),
     ];
 
```

## 確かめる

```text
> binlens elf relocs samples/elf/main --depth 2
                 再配置 = 10か所
000005A0     C0    DT_RELA = 8か所
000005A0     18      [0] = 0x3DA0 R_X86_64_RELATIVE + 0x1160
000005B8     18      [1] = 0x3DA8 R_X86_64_RELATIVE + 0x1120
000005D0     18      [2] = 0x4008 R_X86_64_RELATIVE + 0x4008
000005E8     18      [3] = 0x3FD8 R_X86_64_GLOB_DAT __libc_start_main@GLIBC_2.34
00000600     18      [4] = 0x3FE0 R_X86_64_GLOB_DAT _ITM_deregisterTMCloneTable
00000618     18      [5] = 0x3FE8 R_X86_64_GLOB_DAT __gmon_start__
00000630     18      [6] = 0x3FF0 R_X86_64_GLOB_DAT _ITM_registerTMCloneTable
00000648     18      [7] = 0x3FF8 R_X86_64_GLOB_DAT __cxa_finalize@GLIBC_2.2.5
00000660     30    DT_JMPREL = 2か所
00000660     18      [0] = 0x3FC8 R_X86_64_JUMP_SLOT printf@GLIBC_2.2.5
00000678     18      [1] = 0x3FD0 R_X86_64_JUMP_SLOT add@LIBADD_1.0
```

```text
> wsl readelf -rW samples/elf/main
Relocation section '.rela.dyn' at offset 0x5a0 contains 8 entries:
0000000000003da0  0000000000000008 R_X86_64_RELATIVE                         1160
0000000000003da8  0000000000000008 R_X86_64_RELATIVE                         1120
0000000000004008  0000000000000008 R_X86_64_RELATIVE                         4008
0000000000003fd8  0000000100000006 R_X86_64_GLOB_DAT      0000000000000000 __libc_start_main@GLIBC_2.34 + 0
0000000000003fe0  0000000200000006 R_X86_64_GLOB_DAT      0000000000000000 _ITM_deregisterTMCloneTable + 0
0000000000003fe8  0000000400000006 R_X86_64_GLOB_DAT      0000000000000000 __gmon_start__ + 0
0000000000003ff0  0000000500000006 R_X86_64_GLOB_DAT      0000000000000000 _ITM_registerTMCloneTable + 0
0000000000003ff8  0000000700000006 R_X86_64_GLOB_DAT      0000000000000000 __cxa_finalize@GLIBC_2.2.5 + 0
Relocation section '.rela.plt' at offset 0x660 contains 2 entries:
0000000000003fc8  0000000300000007 R_X86_64_JUMP_SLOT     0000000000000000 printf@GLIBC_2.2.5 + 0
0000000000003fd0  0000000600000007 R_X86_64_JUMP_SLOT     0000000000000000 add@LIBADD_1.0 + 0
```

（出力は抜粋）

`.o`の再配置も見ます。

```text
> binlens elf relocs samples/elf/lib.o --depth 2
                 再配置 = 23か所
00000520     30    .rela.text = 2か所
00000520     18      [0] = 0x19 R_X86_64_PC32 pc - 0x4
00000538     18      [1] = 0x3D R_X86_64_PLT32 add - 0x4
00000550     18    .rela.data.rel.local = 1か所
00000550     18      [0] = 0x0 R_X86_64_64 counter
00000568    120    .rela.debug_info = 12か所
00000568     18      [0] = 0x8 R_X86_64_32 .debug_abbrev
```

（出力は抜粋）

`addtwo`から`add`への呼び出しが、`.text`の`0x3D`にあります。加算値の`-4`は、相対アドレスの基準が「次の命令」だからです。書き換える4バイトの場所と、次の命令の先頭とは、4バイトずれています。

```text
> binlens elf relocs samples/elf/libadd-relr.so
00000518     18    DT_RELR
00000518      8      項目 = 0x3E00 アドレス
00000520      8      項目 = 0x3 ビットマップ: 0x3E08
00000528      8      項目 = 0x5 ビットマップ: 0x4008
```

（出力は抜粋）

```text
> wsl readelf -rW samples/elf/libadd-relr.so
Relocation section '.relr.dyn' at offset 0x518 contains 3 entries:
  3 offsets
0000000000003e00
0000000000003e08
0000000000004008
```

（出力は抜粋）

**`src/Binlens.Tests/ElfRelocationTests.cs`**

```csharp
// 第34章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfRelocationTests
{
    [Theory]
    [InlineData("elf/main")]
    [InlineData("elf/main-arm64")]
    public void addへの参照が動的再配置にある(string path) =>
        Assert.Contains(new ElfFile(SampleFiles.Read(path)).Relocations!.Items,
            r => r.Table == "DT_JMPREL" && r.Name.StartsWith("add"));

    [Fact]
    public void RELRを展開すると普通の相対再配置と同じ数になる()
    {
        var file = new ElfFile(SampleFiles.Read("elf/libadd-relr.so"));
        Assert.Equal(3, file.Relocations!.Items.Count(r => r.Table == "DT_RELR"));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Theory]
    [InlineData("elf/lib.o")]
    [InlineData("elf/lib-be.o")]
    [InlineData("elf/lib-32.o")]
    public void オブジェクトファイルの再配置(string path)
    {
        var file = new ElfFile(SampleFiles.Read(path));
        Assert.Contains(file.Relocations!.Items, r => r.Name is "add" or "pc" or "counter");
        Assert.Empty(file.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 114、失敗: 0、スキップ: 0
```

## 壊してみる

`add`用の再配置のシンボル番号を、6から3に変えます。**予想**：`0x3FD0`にも`printf`のアドレスが書かれることになります。`add`を呼んだつもりで、`printf`が動きます。

```powershell
.\samples\patch.ps1 samples/elf/main 0x684 "03"
```

元の値は`06`です。

```text
> binlens elf relocs patched.bin --depth 2
00000660     30    DT_JMPREL = 2か所
00000660     18      [0] = 0x3FC8 R_X86_64_JUMP_SLOT printf@GLIBC_2.2.5
00000678     18      [1] = 0x3FD0 R_X86_64_JUMP_SLOT printf@GLIBC_2.2.5
```

（出力は抜粋）

第15章で、エクスポートの序数を書き換えた実験と同じ結果です。

## まとめ

- ELFの再配置は、場所、種類、シンボル、加算値の組です。
- PEのインポートとベース再配置の、両方の役割を担います。
- `RELR`は、相対再配置だけをアドレスとビットマップで圧縮します。

## 演習

1. **基本**：`r_info`が`0x0000000500000006`のとき、シンボル番号と種類は何ですか。
2. **応用**：`main`が`0x555555554000`に置かれました。`0x3DA0`の再配置で書かれる値は何ですか。
3. **発展**：`RELR`のビットマップの最下位ビットは、常に1です。アドレスと区別できるのはなぜですか。

<details>
<summary>解答例</summary>

1. シンボル5、種類6（`GLOB_DAT`）です。
2. `0x555555554000 + 0x1160 = 0x555555555160`です。
3. 対象の場所は8の倍数（少なくとも偶数）なので、アドレスの最下位ビットは必ず0だからです。

</details>

## 次の章へ

`JUMP_SLOT`だけが、別の表`DT_JMPREL`に分けられていました。その理由は、関数呼び出しの仕組みにあります。

## 参照した情報源

- System V gABI「Relocation」 https://refspecs.linuxfoundation.org/elf/gabi4+/ch4.reloc.html
- x86-64 psABI「Relocation Types」 https://gitlab.com/x86-psABIs/x86-64-ABI
- ELF for the Arm 64-bit Architecture https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst
- `RELR`の提案（generic-abi） https://groups.google.com/g/generic-abi/c/bX460iggiKg
