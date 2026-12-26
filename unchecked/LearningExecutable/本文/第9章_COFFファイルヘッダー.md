# 第9章 COFFファイルヘッダー

## この章の問い

このファイルはどのCPU向けで、EXEなのでしょうか、DLLなのでしょうか。

PEシグネチャのすぐ後ろにある20バイト、**COFFファイルヘッダー**（COFF file header）に両方の答えがあります。

## 手で読む

`samples/pe/x64/mathlib.dll`の0xFCから

```text
000000FC  64 86 09 00 83 6A 05 52  00 00 00 00 00 00 00 00  d....j.R........
0000010C  F0 00 22 20                                       .."
```

「2、2、4、4、4、2、2バイト」に区切ります。

| 位置 | バイト列 | 値 |
|---|---|---|
| `0xFC` | `64 86` | `0x8664` |
| `0xFE` | `09 00` | 9 |
| `0x100` | `83 6A 05 52` | `0x52056A83` |
| `0x104` | `00 00 00 00` | 0 |
| `0x108` | `00 00 00 00` | 0 |
| `0x10C` | `F0 00` | 240 |
| `0x10E` | `22 20` | `0x2022` |

最後の`0x2022`は、`0x2000 + 0x20 + 0x2`です。1ビットずつに意味があります。

## 仕様を読む

COFFは**Common Object File Format**の略で、PEより古い書式です。コンパイラーが出力する`.obj`も、この同じヘッダーで始まります。

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `Machine` | 対象のCPU。**ローダーが読む**。合わなければ起動しない |
| 0x02 | 2 | `NumberOfSections` | セクションの個数（第12章）。**ローダーが読む** |
| 0x04 | 4 | `TimeDateStamp` | 作成日時。ただし日時とは限らない（後述） |
| 0x08 | 4 | `PointerToSymbolTable` | 古いシンボル表の位置。実行ファイルでは0 |
| 0x0C | 4 | `NumberOfSymbols` | 同じく個数。実行ファイルでは0 |
| 0x10 | 2 | `SizeOfOptionalHeader` | 次に続くヘッダーのサイズ。**ローダーが読む** |
| 0x12 | 2 | `Characteristics` | 性質を表すビットの集まり。**ローダーが読む** |

### Machine

| 値 | CPU |
|---|---|
| `0x014C` | x86 |
| `0x8664` | x64 |
| `0xAA64` | Arm64 |

Arm64ECのファイルは、ここが`0x8664`です。`Machine`だけでは見分けられません。種明かしは第26章です。

### Characteristicsの主なビット

| 値 | 名前 | 意味 |
|---|---|---|
| `0x0002` | `EXECUTABLE_IMAGE` | リンクが成功し、実行できる形になっている |
| `0x0020` | `LARGE_ADDRESS_AWARE` | 2GBを超えるアドレスを扱える |
| `0x0100` | `32BIT_MACHINE` | 32ビットのCPU向け |
| `0x2000` | `DLL` | DLLである |

**DLLかどうかは、このビットで決まります。** 拡張子ではありません。`.ocx`や`.cpl`という名前のDLLもあります。逆に、`.dll`と名付けたEXEも作れます。

名前に反して、`EXECUTABLE_IMAGE`はDLLにも付きます。「EXEである」という意味ではないので注意してください。

### 日時とは限らないTimeDateStamp

本来は、1970年1月1日からの秒数です。ところが`mathlib.dll`の値を日時として読むと、2013年になります。ビルドしたのは2026年です。

理由は、リンカーに`/Brepro`を付けたからです。これは**再現可能ビルド**（reproducible build）のためのオプションです。日時を書くと、同じソースから作ってもファイルが毎回変わります。そこで日時の代わりに、内容から計算した値を書きます。

したがって、この値だけを見て「2013年のファイルだ」と判断してはいけません。見分け方は第21章で説明します。

## 実装する

### 段階1：名前の対応表

数値に名前を添える処理は、以後ずっと使います。値と1対1で対応するものと、ビットの組み合わせの2種類です。

**`src/Binlens.Core/Names.cs`**

```csharp
// 第9章 数値と名前の対応
namespace Binlens.Core;

public static class Names
{
    public static Func<ulong, string> Of(params (ulong Value, string Name)[] table) => value =>
    {
        foreach (var (v, name) in table)
            if (v == value) return name;
        return "（未知の値）";
    };

    /// <summary>ビットごとの意味を「A | B」の形で並べる。説明できないビットは16進で残す。</summary>
    public static Func<ulong, string> Flags(params (ulong Bit, string Name)[] table) => value =>
    {
        var names = new List<string>();
        foreach (var (bit, name) in table)
        {
            if ((value & bit) != bit) continue;
            names.Add(name);
            value &= ~bit;
        }
        if (value != 0) names.Add($"0x{value:X}");
        return string.Join(" | ", names);
    };
}
```

未知の値やビットは、捨てずにそのまま表示します。仕様は拡張されるので、知らない値は「不正」とは限りません。

### 段階2：COFFヘッダー

**`src/Binlens.Core/Pe/PeFile.Coff.cs`**

```csharp
// 第9章 COFFファイルヘッダー
namespace Binlens.Core.Pe;

public sealed record CoffHeader(Node Node, ushort Machine, int SectionCount, long OptionalOffset,
    int OptionalSize, ushort Characteristics)
{
    public bool IsDll => (Characteristics & 0x2000) != 0;
}

public sealed partial class PeFile
{
    public const ushort MachineX86 = 0x014C, MachineX64 = 0x8664, MachineArm64 = 0xAA64;

    public static readonly Func<ulong, string> MachineName = Names.Of(
        (MachineX86, "x86"), (MachineX64, "x64"), (MachineArm64, "Arm64"),
        (0xA641, "Arm64EC"), (0xA64E, "Arm64X"), (0x01C4, "Arm（Thumb-2）"), (0, "不問"));

    private static readonly Func<ulong, string> CoffFlags = Names.Flags(
        (0x0001, "RELOCS_STRIPPED"), (0x0002, "EXECUTABLE_IMAGE"), (0x0020, "LARGE_ADDRESS_AWARE"),
        (0x0100, "32BIT_MACHINE"), (0x0200, "DEBUG_STRIPPED"), (0x1000, "SYSTEM"), (0x2000, "DLL"));

    public CoffHeader? Coff => field ??= ReadCoff();

    private CoffHeader? ReadCoff()
    {
        if (Dos is null) return null;
        long start = Dos.PeOffset + 4;
        if (StructReader.Open(_view, start, 20, "COFFファイルヘッダー") is not { } r) return null;
        ushort machine = r.U16("Machine", MachineName);
        ushort sections = r.U16("NumberOfSections");
        r.U32("TimeDateStamp", v =>
            $"日時なら {DateTimeOffset.FromUnixTimeSeconds((long)v):yyyy-MM-dd HH:mm:ss} UTC");
        r.U32("PointerToSymbolTable");
        r.U32("NumberOfSymbols");
        ushort optionalSize = r.U16("SizeOfOptionalHeader");
        ushort flags = r.U16("Characteristics", CoffFlags);
        return new CoffHeader(r.Node, machine, sections, start + 20, optionalSize, flags);
    }
}
```

`OptionalOffset`と`OptionalSize`は、次の章で使います。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -28,4 +28,5 @@
         new("pe dos", "DOSヘッダー", PeCommand.Of(f => f.Dos?.Node)),
         new("pe rich", "Richヘッダー（非公開の構造）", PeCommand.Of(f => f.Rich)),
+        new("pe coff", "COFFファイルヘッダー", PeCommand.Of(f => f.Coff?.Node)),
     ];
 
```

## 確かめる

```text
> binlens pe coff samples/pe/x64/mathlib.dll
000000FC     14  COFFファイルヘッダー
000000FC      2    Machine = 0x8664 x64
000000FE      2    NumberOfSections = 0x9
00000100      4    TimeDateStamp = 0x52056A83 日時なら 2013-08-09 22:17:39 UTC
00000104      4    PointerToSymbolTable = 0x0
00000108      4    NumberOfSymbols = 0x0
0000010C      2    SizeOfOptionalHeader = 0xF0 (240)
0000010E      2    Characteristics = 0x2022 EXECUTABLE_IMAGE | LARGE_ADDRESS_AWARE | DLL
```

```text
> dumpbin /nologo /headers samples/pe/x64/mathlib.dll
FILE HEADER VALUES
            8664 machine (x64)
               9 number of sections
        52056A83 time date stamp
               0 file pointer to symbol table
               0 number of symbols
              F0 size of optional header
            2022 characteristics
                   Executable
                   Application can handle large (>2GB) addresses
                   DLL

OPTIONAL HEADER VALUES
```

（出力は抜粋）

`dumpbin`は、この値を日時として表示しませんでした。再現可能ビルドの印に気づいているからです。`/Brepro`を付けていない`app.exe`では、日時として意味のある値になっています。

```text
> binlens pe coff samples/pe/x64/app.exe
00000108      4    TimeDateStamp = 0x6B2DB8D9 日時なら 2026-12-25 00:29:13 UTC
```

（出力は抜粋）

**`src/Binlens.Tests/PeCoffTests.cs`**

```csharp
// 第9章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeCoffTests
{
    [Theory]
    [InlineData("pe/x64/app.exe", PeFile.MachineX64, false)]
    [InlineData("pe/x64/mathlib.dll", PeFile.MachineX64, true)]
    [InlineData("pe/x86/mathlib.dll", PeFile.MachineX86, true)]
    [InlineData("pe/arm64/app.exe", PeFile.MachineArm64, false)]
    public void CPUと種別(string path, ushort machine, bool isDll)
    {
        CoffHeader coff = new PeFile(SampleFiles.Read(path)).Coff!;
        Assert.Equal((machine, isDll), (coff.Machine, coff.IsDll));
    }

    [Fact]
    public void DLLかどうかはファイル名ではなくフラグで決まる()
    {
        byte[] dll = SampleFiles.Read("pe/x64/mathlib.dll");
        long flags = new PeFile(dll).Coff!.Node.Children[^1].Offset;
        byte high = (byte)(dll[flags + 1] & ~0x20); // 0x2000（DLL）を消す
        Assert.False(new PeFile(SampleFiles.Patch(dll, flags + 1, high)).Coff!.IsDll);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 33、失敗: 0、スキップ: 0
```

## 壊してみる

`Characteristics`から`0x2000`を取り除きます。**予想**：ファイル名も中身も`mathlib.dll`のままなのに、`dumpbin`は種類をDLLではなくEXEと表示します。

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x10E "22 00"
```

元の値は`22 20`です。

```text
> dumpbin /nologo /headers patched.bin
File Type: EXECUTABLE IMAGE
```

（出力は抜粋）

1ビットが、ファイルの種類を決めていました。

## まとめ

- `Machine`がCPUを、`Characteristics`の`0x2000`がDLLかどうかを表します。
- `TimeDateStamp`は、再現可能ビルドでは日時ではありません。
- 実行ファイルでは、COFFのシンボル表は使われません。

## 演習

1. **基本**：`samples/pe/x86/mathlib.dll`の`Characteristics`を、ビットに分解してください。
2. **応用**：`TimeDateStamp`は32ビットの符号なし整数です。日時として使えるのは、何年ごろまででしょうか。
3. **発展**：`samples/cs/linux-x64/Hello.dll`の`Machine`を調べてください。Linux向けなのにPEである点も含めて、何がわかりますか。

<details>
<summary>解答例</summary>

1. `0x2102 = 0x2000 + 0x100 + 0x2`で、DLL、32ビット、実行できる形です。
2. 符号なしなら2106年です。符号つきとして扱うプログラムでは2038年に負の値になります。
3. この環境では`0x8664`（x64）でした。C#の`Hello.dll`は、どのOS向けでもPE形式の入れ物に入っています。

</details>

## 次の章へ

`SizeOfOptionalHeader`は240でした。この240バイトに、ローダーが配置場所と開始位置を決めるための情報が入っています。

## 参照した情報源

- Microsoft Learn「PE Format」COFF File Header、Machine Types、Characteristics https://learn.microsoft.com/windows/win32/debug/pe-format#coff-file-header-object-and-image
- Microsoft Learn「/Brepro」に関連する説明（PE FormatのDebug Type `IMAGE_DEBUG_TYPE_REPRO`） https://learn.microsoft.com/windows/win32/debug/pe-format#debug-type
