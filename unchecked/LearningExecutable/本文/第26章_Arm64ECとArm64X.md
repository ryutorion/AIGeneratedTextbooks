# 第26章 Arm64ECとArm64X

## この章の問い

1つのファイルに、2つのCPU向けのコードを入れるにはどうするのでしょうか。

まず、**どの範囲がどのCPU向けかを示す表**を持たせます。さらにArm64Xでは、**読み込むときにヘッダーを書き換えて**、別のCPU向けのファイルに変身させます。

## 手で読む

`samples/pe/arm64x/mathlib.dll`の`Machine`を見ます。

`samples/pe/arm64x/mathlib.dll`の0xF4から

```text
000000F4  64 AA                                             d.
```

`0xAA64`、Arm64です。次に、動的再配置という一覧を見ます。場所の求め方は後で説明します。

`samples/pe/arm64x/mathlib.dll`の0x72A4から

```text
000072A4  01 00 00 00 50 01 00 00  06 00 00 00 00 00 00 00  ....P...........
000072B4  44 01 00 00 00 00 00 00  38 00 00 00 F4 50 64 86  D.......8....Pd.
000072C4  18 91 20 50 00 00 78 91  60 81 00 00 7C 91 90 00  .. P..x.`...|...
```

- `0x72AC`の`6`は、Arm64X用の一覧であることを示します。
- `0x72C0`の`F4 50`は、`0x50F4`です。
- `0x72C2`の`64 86`は、`0x8664`です。

`0x50F4`の下位12ビットは`0x0F4`、つまり`Machine`の位置です。続く値は`0x8664`、x64です。「**`Machine`をx64に書き換えよ**」という指示が、ファイルの中に入っていました。

## 仕様を読む

### 3つの種類

| 種類 | ファイル上の`Machine` | 用途 |
|---|---|---|
| Arm64 | `0xAA64` | Arm64のプロセス専用 |
| **Arm64EC** | `0x8664` | x64のプロセスの中で動く、Arm64の命令 |
| **Arm64X** | `0xAA64` | どちらのプロセスにも読み込める |

Arm64版のWindowsでは、x64のプログラムも変換しながら動きます。Arm64ECのECは「emulation compatible」（エミュレーション互換）の略です。x64のプロセスの中に、変換の要らない速いコードを混ぜられます。

Arm64ECのファイルは、外からはx64のファイルに見えます。それがx64のプロセスに読み込まれる条件だからです。したがって、**`Machine`だけを見て「x64のコードが入っている」と判断すると間違えます。**

### 見分け方

Load Config（第22章）の`CHPEMetadataPointer`が0でなければ、Arm64ECかArm64Xです。指す先には次の情報があります。

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Version` | 版 |
| 0x04 | 4 | `CodeMap` | コード範囲の表（RVA） |
| 0x08 | 4 | `CodeMapCount` | その個数 |

この先にも多くのフィールドがありますが、本書では使いません。

コード範囲の表は、1件8バイトです。開始RVAの**下位2ビット**が種類を表します。0がArm64、1がArm64EC、2がx64です。

### 動的再配置

書き換えの一覧は、Load Configの`DynamicValueRelocTableSection`番目のセクションの、`DynamicValueRelocTableOffset`の位置にあります。このファイルでは7番目のセクションの`0xA4`です。

```text
項目16ビット = │サイズ 2│種類 2│ページ内の位置 12│ ＋ 書き込む値

0x50F4 = 01 01 0000 1111 0100
         │  │  └ 位置 0x0F4
         │  └ 種類1：次の値を書き込む
         └ サイズ：2の1乗 = 2バイト
```

ページごとのブロックにまとめる点は、第16章のベース再配置と同じです。ローダーは、x64のプロセスに読み込むときだけ、この一覧を適用します。

```text
                    ┌→ Arm64のプロセス：そのまま使う
Arm64Xのファイル ───┤
                    └→ x64のプロセス：書き換えを適用
                         Machine 0xAA64 → 0x8664
                         エントリーポイント、各種の表の位置も変わる
```

## 実装する

**`src/Binlens.Core/Pe/PeFile.Hybrid.cs`**

```csharp
// 第26章 Arm64ECとArm64X
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    public Node? Hybrid => field ??= ReadHybrid();

    private Node? ReadHybrid()
    {
        if (LoadConfig is not { } config || Coff is null || config["CHPEMetadataPointer"] is 0) return null;
        string kind = Coff.Machine == MachineArm64 ? "Arm64X" : "Arm64EC";
        var node = new Node("ハイブリッドPE", 0, 0, $"{kind}（Machineは{MachineName(Coff.Machine)}）");
        if (VaToRva(config["CHPEMetadataPointer"]) is { } rva
            && OpenRva(rva, 12, "ハイブリッドメタデータ") is { } r)
        {
            r.U32("Version");
            uint mapRva = r.U32("CodeMap", _ => "（RVA）");
            uint count = r.U32("CodeMapCount");
            node.Add(r.Node);
            if (OpenRva(mapRva, count * 8L, "コード範囲の表") is { } map)
            {
                r.Node.Add(map.Node);
                for (uint i = 0; i < count; i++)
                {
                    // 開始RVAの下位2ビットが、範囲に入っているコードの種類を表す。
                    map.U32("StartOffset", v => (v & 3) switch { 0 => "Arm64", 1 => "Arm64EC", 2 => "x64", _ => "?" }
                        + $" 0x{v & ~3u:X}から");
                    map.U32("Length");
                }
            }
        }
        if (ReadDynamicRelocations(config) is { } dynamic) node.Add(dynamic);
        return node;
    }

    /// <summary>x64プロセスに読み込まれるときだけ適用される、ヘッダーなどの書き換え一覧。</summary>
    private Node? ReadDynamicRelocations(PeLoadConfig config)
    {
        int section = (int)config["DynamicValueRelocTableSection"]; // 1から数える
        if (section == 0 || Sections?.Items.ElementAtOrDefault(section - 1) is not { } s) return null;
        long at = s.RawPointer + (long)config["DynamicValueRelocTableOffset"];
        if (_view.ReadUInt(at + 4, 4, "動的再配置のサイズ") is not { } size) return null;
        if (StructReader.Open(_view, at, 8 + (long)size, "動的再配置") is not { } r) return null;
        r.U32("Version");
        r.U32("Size");
        while (r.Remaining >= 12)
        {
            ulong symbol = r.U64("Symbol", v => v == 6 ? "ARM64X" : "");
            uint length = r.U32("BaseRelocSize");
            if (length > r.Remaining) { Diagnostics.Add(at, "動的再配置", "BaseRelocSizeが範囲を超えています"); break; }
            if (symbol != 6) { r.Bytes("（この本では扱わない種類）", (int)length); continue; }
            long end = r.Remaining - length;
            while (r.Remaining - end >= 8 && ReadArm64XBlock(r)) { }
            if (r.Remaining > end) r.Bytes("残り", (int)(r.Remaining - end));
        }
        return r.Node;
    }

    private bool ReadArm64XBlock(StructReader r)
    {
        long before = r.Remaining;
        uint page = r.U32("PageRVA");
        uint size = r.U32("BlockSize");
        if (size < 8 || size > before) { Diagnostics.Add(r.Node.Offset, "動的再配置", "BlockSizeが不正です"); return false; }
        while (before - r.Remaining + 2 <= size)
        {
            ushort entry = 0;
            // 位置12ビット、種類2ビット、サイズや倍率2ビット。
            entry = r.U16("書き換え", v => v == 0 ? "（詰め物）" : $"RVA 0x{page + (v & 0xFFF):X} "
                + ((v >> 12 & 3) switch { 0 => $"{1 << (int)(v >> 14)}バイトを0にする",
                    1 => $"{1 << (int)(v >> 14)}バイトを次の値にする", 2 => "次の値×倍率を足し引きする", _ => "?" }));
            if (entry == 0) continue;
            int length = (entry >> 12 & 3) switch { 1 => 1 << (entry >> 14), 2 => 2, _ => 0 };
            if (length == 4) r.U32("値");
            else if (length == 8) r.U64("値");
            else if (length == 2) r.U16("値");
            else if (length == 1) r.U8("値");
        }
        return true;
    }
}
```

`CHPEMetadataPointer`がないファイルでは`null`を返します。`PeLoadConfig`は、存在しないフィールドを0として返すので、古いファイルでも特別扱いは要りません。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -44,4 +44,5 @@
         new("pe cli", "CLIヘッダーとメタデータ", PeCommand.Of(f => f.Cli?.Node)),
         new("pe metadata", "メタデータの表", PeCommand.Of(f => f.Metadata?.Node)),
+        new("pe hybrid", "Arm64EC / Arm64X", PeCommand.Of(f => f.Hybrid)),
     ];
 
```

## 確かめる

```text
> binlens pe hybrid samples/pe/arm64x/mathlib.dll
                 ハイブリッドPE = Arm64X（MachineはArm64）
00004A30      C    ハイブリッドメタデータ
00004A30      4      Version = 0x2
00004A34      4      CodeMap = 0x76A8 （RVA）
00004A38      4      CodeMapCount = 0x3
00004EA8     18      コード範囲の表
00004EA8      4        StartOffset = 0x1000 Arm64 0x1000から
00004EAC      4        Length = 0xF88 (3976)
00004EB0      4        StartOffset = 0x2001 Arm64EC 0x2000から
00004EB4      4        Length = 0x1A24 (6692)
00004EB8      4        StartOffset = 0x4002 x64 0x4000から
00004EBC      4        Length = 0x1030 (4144)
000072A4    158    動的再配置
000072A4      4      Version = 0x1
000072A8      4      Size = 0x150 (336)
000072AC      8      Symbol = 0x6 ARM64X
000072B4      4      BaseRelocSize = 0x144 (324)
000072B8      4      PageRVA = 0x0
000072BC      4      BlockSize = 0x38 (56)
000072C0      2      書き換え = 0x50F4 RVA 0xF4 2バイトを次の値にする
000072C2      2      値 = 0x8664 (34404)
000072C4      2      書き換え = 0x9118 RVA 0x118 4バイトを次の値にする
000072C6      4      値 = 0x5020 (20512)
000072CA      2      書き換え = 0x9178 RVA 0x178 4バイトを次の値にする
000072CC      4      値 = 0x8160 (33120)
000072D0      2      書き換え = 0x917C RVA 0x17C 4バイトを次の値にする
```

（出力は抜粋）

`dumpbin`は、`Machine`の横に`ARM64X`と書き添えます。

```text
> dumpbin /nologo /headers samples/pe/arm64x/mathlib.dll
            AA64 machine (ARM64) (ARM64X)
```

（出力は抜粋）

書き換えの一覧は、`llvm-readobj`で確かめられます。

```text
> llvm-readobj --coff-load-config samples/pe/arm64x/mathlib.dll
  Arm64X [
    Entry [
      RVA: 0xF4
      Type: VALUE
      Size: 0x2
      Value: 0x8664
    ]
    Entry [
      RVA: 0x118
      Type: VALUE
      Size: 0x4
      Value: 0x5020
    ]
    Arm64X [
      Entry [
        RVA: 0xF4
        Type: VALUE
        Size: 0x2
        Value: 0x8664
      ]
      Entry [
        RVA: 0x118
        Type: VALUE
        Size: 0x4
        Value: 0x5020
      ]
```

（出力は抜粋）

```text
> dumpbin /nologo /loadconfig samples/pe/arm64x/mathlib.dll
    Hybrid Code Address Range Table

                Address Range
          ----------------------
          arm64  0000000180001000 - 0000000180001F87 (00001000 - 00001F87)
        arm64ec  0000000180002000 - 0000000180003A23 (00002000 - 00003A23)
            x64  0000000180004000 - 000000018000502F (00004000 - 0000502F)

```

（出力は抜粋）

3つの範囲が一致しました。Arm64ECのファイルも調べます。

```text
> binlens pe hybrid samples/pe/arm64ec/mathlib.dll
                 ハイブリッドPE = Arm64EC（Machineはx64）
000099F0      C    ハイブリッドメタデータ
000099F0      4      Version = 0x2
000099F4      4      CodeMap = 0xC5A8 （RVA）
000099F8      4      CodeMapCount = 0x2
00009DA8     10      コード範囲の表
00009DA8      4        StartOffset = 0x1001 Arm64EC 0x1000から
00009DAC      4        Length = 0x797C (31100)
00009DB0      4        StartOffset = 0x9002 x64 0x9000から
00009DB4      4        Length = 0x1030 (4144)
```

**`src/Binlens.Tests/PeHybridTests.cs`**

```csharp
// 第26章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeHybridTests
{
    [Theory]
    [InlineData("pe/arm64ec/mathlib.dll", PeFile.MachineX64, "Arm64EC")]
    [InlineData("pe/arm64x/mathlib.dll", PeFile.MachineArm64, "Arm64X")]
    public void MachineだけではわからないハイブリッドPE(string path, ushort machine, string kind)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.Equal(machine, file.Coff!.Machine);
        Assert.StartsWith(kind, file.Hybrid!.Value);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 普通のArm64はハイブリッドではない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/arm64/mathlib.dll")).Hybrid);

    [Fact]
    public void Arm64Xの動的再配置はMachineをx64に書き換える()
    {
        var file = new PeFile(SampleFiles.Read("pe/arm64x/mathlib.dll"));
        var nodes = file.Hybrid!.Descendants().ToList();
        int first = nodes.FindIndex(n => n.Name == "書き換え");
        Assert.Contains($"RVA 0x{file.Coff!.Node.Offset:X} ", nodes[first].Value);
        Assert.StartsWith("0x8664", nodes[first + 1].Value);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 80、失敗: 0、スキップ: 0
```

## 壊してみる

書き換えのブロックのサイズを0にします。**予想**：先へ進めないので、診断を出して、残りを1つのかたまりとして表示します。

```powershell
.\samples\patch.ps1 samples/pe/arm64x/mathlib.dll 0x72BC "00 00"
```

元の値は`38 00`です。

```text
> binlens pe hybrid patched.bin
000072A4    158    動的再配置
000072B8      4      PageRVA = 0x0
000072BC      4      BlockSize = 0x0
000072C0    13C      残り = F4506486189120500000789160810000...
診断 [0x72A4] 動的再配置: BlockSizeが不正です
```

（出力は抜粋）

## まとめ

- Arm64ECは、x64に見えるがArm64の命令を含むファイルです。
- Arm64Xは、書き換えの一覧を持ち、どちらのプロセスにも読み込めます。
- `Machine`だけでは、中のコードの種類はわかりません。

## 演習

1. **基本**：項目`0x9118`を分解し、何バイトをどこに書き込むかを答えてください。
2. **応用**：`mathlib.dll`（Arm64X）が、x64のプロセスで使うエントリーポイントのRVAを求めてください。
3. **発展**：Arm64XのDLLが、Arm64とx64の2つのDLLを別々に用意する方法より優れている点を挙げてください。

<details>
<summary>解答例</summary>

1. `1001 0001 0001 1000`です。サイズは2の2乗で4バイト、種類は1（値を書き込む）、位置は`0x118`です。
2. `0x118`は`AddressOfEntryPoint`の位置です。`binlens`の出力で、その行の次にある値`0x5020`が答えです。
3. ファイル名とフォルダーが1つで済み、呼び出す側がCPUを区別しなくてよい点です。代わりに、ファイルは大きくなります。

</details>

## 次の章へ

PEの各部を読み終えました。次の部では、同じ問題をLinuxのELFがどう解いたかを見ます。似ている点と違う点を意識すると、理解が深まります。

## 参照した情報源

- Microsoft Learn「Arm64X PE files」 https://learn.microsoft.com/windows/arm/arm64x-pe
- Microsoft Learn「Arm64EC」 https://learn.microsoft.com/windows/arm/arm64ec
- Windows SDK `winnt.h`（`IMAGE_DYNAMIC_RELOCATION_TABLE`、`IMAGE_LOAD_CONFIG_DIRECTORY64`）
- LLVM `llvm/include/llvm/Object/COFF.h`（`chpe_metadata`、`chpe_range_entry`、`Arm64XRelocRef`） https://github.com/llvm/llvm-project/blob/main/llvm/include/llvm/Object/COFF.h

## 要確認

- ハイブリッドメタデータと、Arm64X用の書き換え項目の形式は、Microsoft Learnにも、使用したSDKの`winnt.h`にも説明がありません。本章の内容は、LLVMの実装と、`dumpbin`、`llvm-readobj`の表示から確かめたものです。
