# 第36章 PIEと共有ライブラリ

## この章の問い

`e_type`が同じ`ET_DYN`なのに、なぜ片方は実行でき、もう片方はライブラリなのでしょうか。

どちらも「**どこに置いてもよいファイル**」だからです。`e_type`は、実行ファイルかライブラリかではなく、置き場所を選べるかどうかを表しています。用途を見分けるには、別の手がかりが要ります。

## 手で読む

2つのファイルの`e_type`を比べます。

`samples/elf/main`の0x10から

```text
00000010  03 00                                             ..
```

`samples/elf/libadd.so`の0x10から

```text
00000010  03 00                                             ..
```

どちらも3です。次に、`main`の`DT_FLAGS_1`を見ます。第31章の一覧では22番なので、`0x2DB0 + 16 × 22 = 0x2F10`です。

`samples/elf/main`の0x2F10から

```text
00002F10  FB FF FF 6F 00 00 00 00  01 00 00 08 00 00 00 00  ...o............
```

値は`0x08000001`です。`0x08000000`が、実行ファイルであることを示す`DF_1_PIE`です。

## 仕様を読む

### PIEとは

**PIE**（position-independent executable、位置独立実行ファイル）は、どのアドレスに置いても動く実行ファイルです。置き場所を毎回変えるASLRを、プログラム本体にも適用するために広まりました。

もともと、どこに置いてもよいのは共有ライブラリだけで、そのための値が`ET_DYN`でした。カーネルと動的ローダーがすでに`ET_DYN`を扱えたので、PIEは同じ値を使って実現されました。

### 手がかり

| 手がかり | PIE | 共有ライブラリ | 確かさ |
|---|---|---|---|
| `DF_1_PIE` | あり | なし | 高い。ただし古いリンカーは付けない |
| `PT_INTERP` | ふつうあり | ふつうなし | 例外がある |
| `DT_SONAME` | ふつうなし | ふつうあり | 付け忘れもある |
| 拡張子`.so` | ― | ― | 当てにならない |

例外の代表は、`libc.so.6`です。共有ライブラリですが、直接実行すると版の情報を表示するために、`PT_INTERP`を持つことがあります。

逆に、静的リンクされたPIEには`PT_INTERP`がありません。`DF_1_PIE`が手がかりになります。

**正解が1つのフィールドに書かれていないので、判定は推定を含みます。** 本書のツールは、結論と一緒に根拠を表示します。

### PEとの比較

PEでは`Characteristics`の1ビットで決まりました（第9章）。ELFには、これに当たる確実な印がありません。

## 実装する

**`src/Binlens.Core/Elf/ElfFile.Kind.cs`**

```csharp
// 第36章 PIEと共有ライブラリの見分け
namespace Binlens.Core.Elf;

public sealed record ElfKind(Node Node, string Description, bool IsLibrary);

public sealed partial class ElfFile
{
    public ElfKind Kind => field ??= ReadKind();

    private ElfKind ReadKind()
    {
        bool pieFlag = ((Dynamic?[DtFlags1] ?? 0) & 0x08000000) != 0;
        bool interpreter = Segments?.Items.Any(s => s.Type == PtInterp) ?? false;
        string? soName = Dynamic?.SoName;
        (string text, bool library) = Header?.Type switch
        {
            1 => ("再配置可能ファイル（.o）", false),
            2 => ("位置固定の実行ファイル", false),
            3 when pieFlag => ("位置独立実行ファイル（PIE）", false),
            3 when interpreter && soName is null => ("位置独立実行ファイル（PIE）と推定", false),
            3 => ("共有ライブラリ", true),
            _ => ("不明", false),
        };
        var node = new Node("種別", 0, 0, text);
        node.Add("e_type", TypeName(Header?.Type ?? 0));
        node.Add("DF_1_PIE", pieFlag ? "あり" : "なし");
        node.Add("PT_INTERP", interpreter ? "あり" : "なし");
        node.Add("DT_SONAME", soName ?? "なし");
        return new ElfKind(node, text, library);
    }
}
```

`DF_1_PIE`があれば断定し、`PT_INTERP`だけなら「と推定」と書き添えます。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -55,4 +55,5 @@
         new("elf relocs", "再配置", ElfCommand.Of(f => f.Relocations?.Node)),
         new("elf plt", "PLTとGOT", ElfCommand.Of(f => f.Plt)),
+        new("elf kind", "PIEか共有ライブラリか", ElfCommand.Of(f => f.Kind.Node)),
     ];
 
```

## 確かめる

```text
> binlens elf kind samples/elf/main
                 種別 = 位置独立実行ファイル（PIE）
                   e_type = ET_DYN
                   DF_1_PIE = あり
                   PT_INTERP = あり
                   DT_SONAME = なし
```

```text
> binlens elf kind samples/elf/libadd.so
                 種別 = 共有ライブラリ
                   e_type = ET_DYN
                   DF_1_PIE = なし
                   PT_INTERP = なし
                   DT_SONAME = libadd.so
```

```text
> binlens elf kind samples/elf/main-lazy
                 種別 = 位置固定の実行ファイル
                   e_type = ET_EXEC
                   DF_1_PIE = なし
                   PT_INTERP = あり
                   DT_SONAME = なし
```

```text
> wsl readelf -hW samples/elf/main samples/elf/libadd.so samples/elf/main-lazy
  Type:                              DYN (Position-Independent Executable file)
  Type:                              DYN (Shared object file)
  Type:                              EXEC (Executable file)
```

（出力は抜粋）

`readelf`も、`DF_1_PIE`を見て説明を変えています。

**`src/Binlens.Tests/ElfKindTests.cs`**

```csharp
// 第36章
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfKindTests
{
    [Theory]
    [InlineData("elf/main", "位置独立実行ファイル（PIE）", false)]
    [InlineData("elf/main-lazy", "位置固定の実行ファイル", false)]
    [InlineData("elf/libadd.so", "共有ライブラリ", true)]
    [InlineData("elf/lib.o", "再配置可能ファイル（.o）", false)]
    public void 種別(string path, string description, bool isLibrary)
    {
        ElfKind kind = new ElfFile(SampleFiles.Read(path)).Kind;
        Assert.Equal((description, isLibrary), (kind.Description, kind.IsLibrary));
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 120、失敗: 0、スキップ: 0
```

## 壊してみる

`main`から`DF_1_PIE`だけを取り除きます。**予想**：確実な手がかりを失い、`PT_INTERP`からの推定に変わります。

```powershell
.\samples\patch.ps1 samples/elf/main 0x2F18 "01 00 00 00"
```

元の値は`01 00 00 08`です。

```text
> binlens elf kind patched.bin
                 種別 = 位置独立実行ファイル（PIE）と推定
                   e_type = ET_DYN
                   DF_1_PIE = なし
                   PT_INTERP = あり
                   DT_SONAME = なし
```

`readelf`の答えも変わります。

```powershell
.\samples\patch.ps1 samples/elf/main 0x2F18 "01 00 00 00"
```

元の値は`01 00 00 08`です。

```text
> wsl readelf -hW patched.bin
  Type:                              DYN (Shared object file)
```

（出力は抜粋）

## まとめ

- `ET_DYN`は、「どこに置いてもよい」という意味です。
- PIEかどうかは、`DF_1_PIE`、`PT_INTERP`、`DT_SONAME`から判断します。
- 推定が混じるときは、根拠も示します。

## 演習

1. **基本**：`main-lazy`の`e_type`と`e_entry`を調べ、`main`と比べてください。
2. **応用**：`main-lazy`には、相対再配置（`R_X86_64_RELATIVE`）がありますか。理由も答えてください。
3. **発展**：`samples/cs/linux-x64/Hello`は、どの種類でしょうか。`elf kind`で確かめ、根拠を説明してください。

<details>
<summary>解答例</summary>

1. `ET_EXEC`で、`e_entry`は`0x401000`台の大きな値です。固定のアドレスに置かれるからです。
2. ありません。置き場所が決まっているので、アドレスはリンク時に確定しています。
3. `DF_1_PIE`か`PT_INTERP`があれば、PIEです。`binlens`が表示する根拠の行を引用して答えてください。

</details>

## 次の章へ

LinuxのELFを読み終えました。次の部では、Appleのプラットフォームが使うMach-Oに進みます。「ヘッダーの後ろに命令が並ぶ」という、まったく違う発想の形式です。

## 参照した情報源

- System V gABI「ELF Header」 https://refspecs.linuxfoundation.org/elf/gabi4+/ch4.eheader.html
- `ld(1)`（`-pie`） https://man7.org/linux/man-pages/man1/ld.1.html
- glibc `elf/elf.h`（`DF_1_PIE`） https://sourceware.org/git/?p=glibc.git;a=blob;f=elf/elf.h
