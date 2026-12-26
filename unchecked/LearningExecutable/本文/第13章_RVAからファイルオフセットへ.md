# 第13章 RVAからファイルオフセットへ

## この章の問い

RVAが指すデータは、ファイルのどこにあるのでしょうか。

**RVAを含むセクションを探し、セクションの先頭からの距離を足します。** ただし、答えが存在しないRVAもあります。

## 手で読む

デバッグディレクトリのRVAは`0x7A30`でした（第11章）。ファイルのどこでしょうか。必要なセクションの情報を抜き出します。

| 名前 | RVA | メモリ上のサイズ | ファイル上の位置 | ファイル上のサイズ |
|---|---|---|---|---|
| `.text` | `0x1000` | `0x57C3` | `0x400` | `0x5800` |
| `.rdata` | `0x7000` | `0x1CB9` | `0x5C00` | `0x1E00` |
| `.data` | `0x9000` | `0x2C9` | `0x7A00` | `0x200` |

1. `0x7A30`は`0x7000`以上`0x8CB9`未満なので、`.rdata`の中です。
2. セクションの先頭からの距離は`0x7A30 - 0x7000 = 0xA30`です。
3. ファイル上の位置は`0x5C00 + 0xA30 = 0x6630`です。

`samples/pe/x64/mathlib.dll`の0x6630から

```text
00006630  00 00 00 00 83 6A 05 52  00 00 00 00 02 00 00 00  .....j.R........
00006640  24 00 00 00 D0 80 00 00  D0 6C 00 00              $........l..
```

`0x6634`に`83 6A 05 52`があります。第9章で見た`TimeDateStamp`と同じ値なので、正しい場所に着いたとわかります。

では、`.data`の中の`0x9250`はどうでしょうか。距離は`0x250`ですが、ファイル上のサイズは`0x200`しかありません。**このRVAに対応するバイトは、ファイルにありません。**

## 仕様を読む

### 変換の式

```text
delta          = RVA − セクションのVirtualAddress
オフセット     = PointerToRawData + delta          （delta < SizeOfRawData のとき）
```

```text
RVA   0x7000          0x7A30                0x8CB9
      ├───────0xA30────┤                     │
.rdata│████████████████▲█████████████████████│
      ├───────0xA30────┤
ファイル0x5C00         0x6630
```

### 場合分け

| RVAの場所 | 結果 |
|---|---|
| ヘッダーの領域（`SizeOfHeaders`未満） | ヘッダーは先頭からそのまま置かれるので、RVAがそのままオフセット |
| セクションの中、ファイルにもある | 上の式 |
| セクションの中、ファイルにはない | 対応なし。メモリでは0が入る |
| どのセクションにも入らない | 対応なし。不正な値の可能性が高い |

「対応なし」が2種類あることに注意してください。前者は正常、後者はおそらく異常です。

### 誰がこの変換を行うのか

ローダーは行いません。ローダーは先にセクションをメモリへ置くので、RVAに置き場所の先頭を足すだけで読めます。**変換が必要なのは、ファイルのまま読む道具**です。つまり`dumpbin`や本書のツールのためのものです。

## 実装する

**`src/Binlens.Core/Pe/PeFile.Rva.cs`**

```csharp
// 第13章 RVAからファイルオフセットへの変換
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    /// <summary>RVAに対応するセクション。ヘッダー領域や、どこにも属さないRVAでは null。</summary>
    public PeSection? SectionOf(uint rva) => Sections?.Items.FirstOrDefault(s =>
        rva >= s.VirtualAddress && rva - s.VirtualAddress < Math.Max(s.VirtualSize, s.RawSize));

    /// <summary>変換できないときは理由を Error に入れる。</summary>
    public (long? Offset, string Error) TryMapRva(uint rva)
    {
        if (Optional is null) return (null, "ヘッダーを読めていません");
        if (SectionOf(rva) is { } s)
        {
            uint delta = rva - s.VirtualAddress;
            return delta < s.RawSize
                ? ((long)s.RawPointer + delta, "")
                : (null, $"{s.Name}の中ですが、ファイルに対応するバイトがありません（ロード時に0で埋まる）");
        }
        return rva < Optional.SizeOfHeaders
            ? (rva, "")
            : (null, "どのセクションにも属していません");
    }

    /// <summary>変換できなければ診断を残し、必ず範囲外になる -1 を返す。</summary>
    private long MapRva(uint rva, string what)
    {
        var (offset, error) = TryMapRva(rva);
        if (offset is { } at) return at;
        Diagnostics.Add(0, what, $"RVA 0x{rva:X}: {error}");
        return -1;
    }

    /// <summary>RVAで示された構造体を開く。</summary>
    private StructReader? OpenRva(uint rva, long size, string name) =>
        MapRva(rva, name) is >= 0 and var at ? StructReader.Open(_view, at, size, name) : null;

    private string? ReadStringAt(uint rva, string what) =>
        MapRva(rva, what) is >= 0 and var at ? _view.ReadCString(at, what) : null;
}
```

- `SectionOf`は`VirtualSize`と`SizeOfRawData`の大きいほうまでをセクションの範囲とみなします。まれに`VirtualSize`が0のファイルがあり、その場合もローダーは`SizeOfRawData`を使うからです。
- `TryMapRva`は、失敗の理由を文章で返します。
- 下の3つは、以後の章が使う短縮形です。変換に失敗したら`-1`になり、第5章の境界検査が必ず拒否します。

**`src/Binlens.Cli/RvaCommand.cs`**

```csharp
// 第13章 pe rvaコマンド
using Binlens.Core.Pe;

namespace Binlens.Cli;

public static class RvaCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var file = new PeFile(args.ReadFile());
        uint rva = (uint)args.Number(0, 0);
        var (offset, error) = file.TryMapRva(rva);
        output.WriteLine($"RVA 0x{rva:X} / VA 0x{(file.Optional?.ImageBase ?? 0) + rva:X}");
        output.WriteLine($"セクション: {file.SectionOf(rva)?.Name ?? "（なし）"}");
        output.WriteLine(offset is { } at ? $"ファイルオフセット: 0x{at:X}" : $"対応なし: {error}");
        return DiagnosticPrinter.Write(file.Diagnostics, output);
    }
}
```

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -32,4 +32,5 @@
         new("pe directories", "データディレクトリ", PeCommand.Of(f => f.Directories?.Node)),
         new("pe sections", "セクションテーブル", PeCommand.Of(f => f.Sections?.Node)),
+        new("pe rva", "RVA  RVAをファイルオフセットに変換する", RvaCommand.Run),
     ];
 
```

## 確かめる

```text
> binlens pe rva samples/pe/x64/mathlib.dll 0x7A30
RVA 0x7A30 / VA 0x180007A30
セクション: .rdata
ファイルオフセット: 0x6630
```

```text
> binlens pe rva samples/pe/x64/mathlib.dll 0x9250
RVA 0x9250 / VA 0x180009250
セクション: .data
対応なし: .dataの中ですが、ファイルに対応するバイトがありません（ロード時に0で埋まる）
```

```text
> binlens pe rva samples/pe/x64/mathlib.dll 0x3C
RVA 0x3C / VA 0x18000003C
セクション: （なし）
ファイルオフセット: 0x3C
```

第10章の宿題だった、開始位置`0x1430`のファイル上の場所もわかります。

```text
> binlens pe rva samples/pe/x64/mathlib.dll 0x1430
RVA 0x1430 / VA 0x180001430
セクション: .text
ファイルオフセット: 0x830
```

`dumpbin`で、その場所が本当にコードかを確かめます。

```text
> dumpbin /nologo /disasm:bytes /range:0x180001430,0x180001440 samples/pe/x64/mathlib.dll
  0000000180001430: E9 CB 0A 00 00     jmp         0000000180001F00
  0000000180001435: CC                 int         3
  0000000180001436: CC                 int         3
  0000000180001437: CC                 int         3
```

（出力は抜粋）

```text
> binlens dump samples/pe/x64/mathlib.dll 0x830 16
00000830  E9 CB 0A 00 00 CC CC CC  CC CC CC CC CC CC CC CC  ................
```

バイト列が一致しました。

**`src/Binlens.Tests/PeRvaTests.cs`**

```csharp
// 第13章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeRvaTests
{
    private static readonly PeFile File = new(SampleFiles.Read("pe/x64/mathlib.dll"));

    [Fact]
    public void セクションの先頭はPointerToRawDataに対応する()
    {
        foreach (PeSection s in File.Sections!.Items)
            Assert.Equal(s.RawPointer, File.TryMapRva(s.VirtualAddress).Offset);
    }

    [Fact]
    public void ヘッダー領域のRVAはそのままファイルオフセットになる() =>
        Assert.Equal(0x3C, File.TryMapRva(0x3C).Offset);

    [Fact]
    public void メモリにしかない部分は変換できない()
    {
        PeSection data = File.Sections!.Items.First(s => s.VirtualSize > s.RawSize);
        var (offset, error) = File.TryMapRva(data.VirtualAddress + data.RawSize);
        Assert.Null(offset);
        Assert.Contains("0で埋まる", error);
    }

    [Fact]
    public void どこにも属さないRVA() => Assert.Null(File.TryMapRva(0xFFFFFFFF).Offset);
}
```

```text
> dotnet test src/Binlens.Tests
成功: 44、失敗: 0、スキップ: 0
```

## 壊してみる

`.rdata`の`PointerToRawData`を`0x5C00`から`0x5E00`に変えます。1か所の変更で、何が起きるでしょうか。**予想**：`.rdata`にある表がすべて`0x200`ずれて読まれます。RVAは何も変わっていないのに、変換結果だけが狂います。

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x23C "00 5E 00 00"
```

元の値は`00 5C 00 00`です。

```text
> binlens pe rva patched.bin 0x7A30
RVA 0x7A30 / VA 0x180007A30
セクション: .rdata
ファイルオフセット: 0x6830
```

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x23C "00 5E 00 00"
```

元の値は`00 5C 00 00`です。

```text
> dumpbin /nologo /headers patched.bin
File Type: DLL
            7A30 [      54] RVA [size] of Debug Directory
  Debug Directories
        Time Type        Size      RVA  Pointer
```

（出力は抜粋）

`dumpbin`の結果では、目録に`7A30`という正しいRVAが残っているのに、デバッグディレクトリの中身が1件も表示されなくなりました。

セクションテーブルは、すべての変換の土台です。ここが狂うと、後の章で読むほとんどの表が読めなくなります。

## まとめ

- RVAをファイルオフセットに変えるには、セクションを探して距離を足します。
- 対応するバイトがファイルにないRVAもあります。
- この変換は、ファイルのまま読む道具だけに必要です。

## 演習

1. **基本**：`mathlib.dll`のRVA `0x1390`（`Add`関数）のファイルオフセットを、手で求めてください。
2. **応用**：逆に、ファイルオフセット`0x7BE0`に対応するRVAを求めてください。
3. **発展**：2つのセクションのRVAの範囲が重なっているファイルでは、`binlens`はどう動きますか。

<details>
<summary>解答例</summary>

1. `0x1390 - 0x1000 + 0x400 = 0x790`です。
2. `.data`の中です。`0x7BE0 - 0x7A00 + 0x9000 = 0x91E0`です。
3. 先に見つかったセクションで変換します。正しいPEでは重なりは許されないので、重なりを検出して診断を出す改良が考えられます。

</details>

## 次の章へ

変換ができるようになり、データディレクトリの先を読めます。最初は、ほかのDLLの関数を呼び出すためのインポートです。

## 参照した情報源

- Microsoft Learn「PE Format」General Concepts（RVA、VA） https://learn.microsoft.com/windows/win32/debug/pe-format#general-concepts
- Microsoft Learn「PE Format」Section Table https://learn.microsoft.com/windows/win32/debug/pe-format#section-table-section-headers
