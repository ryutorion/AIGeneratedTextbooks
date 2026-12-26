# 第8章 DOSヘッダーとPEの入口

## この章の問い

現代の`.exe`が、なぜ`MZ`で始まるのでしょうか。

**古いMS-DOSで間違って実行されたときに、断りの文を表示するため**です。PEファイルの先頭には、小さなDOSプログラムが今も入っています。Windowsが使うのは、その中のたった2つのフィールドです。

## 手で読む

`samples/pe/x64/mathlib.dll`の0から

```text
00000000  4D 5A 90 00 03 00 00 00  04 00 00 00 FF FF 00 00  MZ..............
00000010  B8 00 00 00 00 00 00 00  40 00 00 00 00 00 00 00  ........@.......
00000020  00 00 00 00 00 00 00 00  00 00 00 00 00 00 00 00  ................
00000030  00 00 00 00 00 00 00 00  00 00 00 00 F8 00 00 00  ................
00000040  0E 1F BA 0E 00 B4 09 CD  21 B8 01 4C CD 21 54 68  ........!..L.!Th
00000050  69 73 20 70 72 6F 67 72  61 6D 20 63 61 6E 6E 6F  is program canno
00000060  74 20 62 65 20 72 75 6E  20 69 6E 20 44 4F 53 20  t be run in DOS 
00000070  6D 6F 64 65 2E 0D 0D 0A  24 00 00 00 00 00 00 00  mode....$.......
00000080  C2 A8 35 AD 86 C9 5B FE  86 C9 5B FE 86 C9 5B FE  ..5...[...[...[.
00000090  8F B1 C8 FE 84 C9 5B FE  49 46 5A FF 84 C9 5B FE  ......[.IFZ...[.
000000A0  FF 48 5A FF 85 C9 5B FE  86 C9 5A FE 9D C9 5B FE  .HZ...[...Z...[.
000000B0  49 46 58 FF 84 C9 5B FE  49 46 5F FF 8E C9 5B FE  IFX...[.IF_...[.
000000C0  49 46 5E FF 8A C9 5B FE  2E 59 5E FF 87 C9 5B FE  IF^...[..Y^...[.
000000D0  2E 59 5B FF 87 C9 5B FE  2E 59 59 FF 87 C9 5B FE  .Y[...[..YY...[.
000000E0  52 69 63 68 86 C9 5B FE  00 00 00 00 00 00 00 00  Rich..[.........
000000F0  00 00 00 00 00 00 00 00  50 45 00 00 64 86 09 00  ........PE..d...
```

順に見ていきましょう。

1. `0x00`の`4D 5A`は`MZ`です。設計者Mark Zbikowskiの頭文字とされます。
2. `0x3C`の`F8 00 00 00`は、リトルエンディアンで`0xF8`です。
3. `0xF8`へ進むと`50 45 00 00`、つまり`PE\0\0`があります。ここからが本来のPEです。
4. `0x4E`から「This program cannot be run in DOS mode.」という文が読めます。

残る`0x80`から`0xE7`には、文字の`Rich`が見えます。これは後で調べます。

## 仕様を読む

### DOSヘッダー

`winnt.h`では`IMAGE_DOS_HEADER`、64バイトです。

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 2 | `e_magic` | 印。必ず`0x5A4D`（`MZ`）。**Windowsのローダーが読む** |
| 0x02 | 2 | `e_cblp` | DOS用。最後のページのバイト数 |
| 0x04 | 2 | `e_cp` | DOS用。ファイルのページ数 |
| 0x08 | 2 | `e_cparhdr` | DOS用。ヘッダーの大きさ（16バイト単位） |
| 0x10 | 2 | `e_sp` | DOS用。スタックの初期値 |
| 0x18 | 2 | `e_lfarlc` | DOS用。再配置表の位置 |
| 0x3C | 4 | `e_lfanew` | PEシグネチャのファイルオフセット。**Windowsのローダーが読む** |

間の項目もすべてDOSのためのもので、Windowsは使いません。最後の`e_lfanew`は、新しい形式への入口として後から加えられたフィールドです。名前は「file address of new exe header」の略とされます。

```text
0x00  ┌──────────────────┐
      │ DOSヘッダー      │ e_lfanew ──┐
0x40  ├──────────────────┤            │
      │ DOSスタブ        │ 断りの文    │
0x80  ├──────────────────┤            │
      │ Richヘッダー     │ 非公開      │
0xF8  ├──────────────────┤ ←──────────┘
      │ PE\0\0           │ PEシグネチャ
0xFC  ├──────────────────┤
      │ COFFヘッダー…    │ 第9章
```

`e_lfanew`の値は、ファイルによって違います。`mathlib.dll`では`0xF8`ですが、`Hello.exe`では`0xE0`でした。**固定値と思い込んではいけません。**

### Richヘッダー（非公開の構造）

> この項は、公開された仕様ではなく、**ファイルの観察と、広く知られた解析結果**に基づきます。Microsoftは書式を公開していません。

DOSスタブとPEシグネチャの間に、Microsoftのリンカーは暗号めいたデータを書き込みます。観察されている形は次のとおりです。

- 末尾に`Rich`という文字と、4バイトの鍵があります。
- その前のデータは、4バイトごとに鍵とXORされています。
- XORを戻すと、先頭に`DanS`という文字と、詰め物の0が3つ現れます。
- 続いて「製品IDとビルド番号」「個数」の組が並びます。ビルドに使われたツールの種類と回数を表すと考えられています。

手で確かめましょう。`0x80`の4バイトは`C2 A8 35 AD`、鍵は`0xE4`の`86 C9 5B FE`です。1バイトずつXORすると`44 61 6E 53`、文字にすると`DanS`です。

ローダーは、この部分を読みません。なくてもプログラムは動きます。

## 実装する

### 段階1：DOSヘッダー

PE用のクラス`PeFile`を作ります。章ごとに`partial`のファイルを1つずつ足し、前の章のファイルにはなるべく触れません。

**`src/Binlens.Core/Pe/PeFile.cs`**

```csharp
// 第8章 PEファイルの入口：DOSヘッダーとPEシグネチャ
namespace Binlens.Core.Pe;

public sealed record DosHeader(Node Node, long PeOffset);

/// <summary>PEファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class PeFile
{
    private readonly ByteView _view;

    public PeFile(ReadOnlyMemory<byte> data) =>
        _view = new ByteView(data, Endian.Little, Diagnostics);

    public Diagnostics Diagnostics { get; } = new();

    /// <summary>DOSヘッダー。PEシグネチャまでたどれなければ null。</summary>
    public DosHeader? Dos => field ??= ReadDos();

    private DosHeader? ReadDos()
    {
        if (StructReader.Open(_view, 0, 0x40, "DOSヘッダー") is not { } r) return null;
        ushort magic = r.U16("e_magic", v => v == 0x5A4D ? "\"MZ\"" : "");
        foreach (string name in (string[])["e_cblp", "e_cp", "e_crlc", "e_cparhdr", "e_minalloc",
            "e_maxalloc", "e_ss", "e_sp", "e_csum", "e_ip", "e_cs", "e_lfarlc", "e_ovno"])
            r.U16(name);
        r.Bytes("e_res", 8);
        r.U16("e_oemid");
        r.U16("e_oeminfo");
        r.Bytes("e_res2", 20);
        uint lfanew = r.U32("e_lfanew");
        if (magic != 0x5A4D) { _view.Report(0, "e_magic", "\"MZ\"ではありません"); return null; }

        if (StructReader.Open(_view, lfanew, 4, "PEシグネチャ") is not { } s) return null;
        uint signature = s.U32("Signature", v => v == 0x4550 ? "\"PE\\0\\0\"" : "");
        r.Node.Add(s.Node);
        if (signature == 0x4550) return new DosHeader(r.Node, lfanew);
        _view.Report(lfanew, "PEシグネチャ", "\"PE\\0\\0\"ではありません");
        return null;
    }
}
```

`Dos`プロパティの`field ??= ReadDos()`は、C# 14の`field`キーワードを使った書き方です。最初に参照されたときに一度だけ読み、結果を覚えます。失敗して`null`のときは再び読みに行きますが、同じ診断は一度しか記録されないので害はありません。

### 段階2：Richヘッダー

**`src/Binlens.Core/Pe/PeFile.Rich.cs`**

```csharp
// 第8章 Richヘッダー：Microsoftのリンカーが残す、仕様が公開されていない構造
using System.Buffers.Binary;

namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    private const uint RichMark = 0x68636952; // "Rich"
    private const uint DansMark = 0x536E6144; // "DanS"

    public Node? Rich => field ??= ReadRich();

    private Node? ReadRich()
    {
        if (Dos is null || !_view.TryGet(0, Dos.PeOffset, "DOS領域", out var area)) return null;
        for (int end = 0x40; end + 8 <= area.Length; end += 4)
        {
            if (BinaryPrimitives.ReadUInt32LittleEndian(area[end..]) != RichMark) continue;
            uint key = BinaryPrimitives.ReadUInt32LittleEndian(area[(end + 4)..]);
            for (int start = end - 4; start >= 0x40; start -= 4)
            {
                if ((BinaryPrimitives.ReadUInt32LittleEndian(area[start..]) ^ key) != DansMark) continue;
                var node = new Node("Richヘッダー（非公開）", start, end + 8 - start, $"XORキー 0x{key:X8}");
                for (int at = start + 16; at + 8 <= end; at += 8)
                {
                    uint id = BinaryPrimitives.ReadUInt32LittleEndian(area[at..]) ^ key;
                    uint count = BinaryPrimitives.ReadUInt32LittleEndian(area[(at + 4)..]) ^ key;
                    node.Add(new Node("項目", at, 8,
                        $"製品ID 0x{id >> 16:X4}, ビルド {id & 0xFFFF}, 個数 {count}"));
                }
                return node;
            }
        }
        return null;
    }
}
```

仕様がないので、見つからなくても診断は出しません。「ない」ことは異常ではないからです。

### 段階3：コマンド

**`src/Binlens.Cli/PeCommand.cs`**

```csharp
// 第8章 peで始まるコマンドの共通部分
using Binlens.Core;
using Binlens.Core.Pe;

namespace Binlens.Cli;

public static class PeCommand
{
    public static Func<CommandArgs, TextWriter, int> Of(Func<PeFile, Node?> read) => (args, output) =>
    {
        var file = new PeFile(args.ReadFile());
        return NodePrinter.Write(read(file), file.Diagnostics, args, output);
    };
}
```

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -26,4 +26,6 @@
         new("read", "位置 型:名前 ...  並びを指定して読む", ReadCommand.Run),
         new("identify", "ファイル形式を判別する", IdentifyCommand.Run),
+        new("pe dos", "DOSヘッダー", PeCommand.Of(f => f.Dos?.Node)),
+        new("pe rich", "Richヘッダー（非公開の構造）", PeCommand.Of(f => f.Rich)),
     ];
 
```

## 確かめる

```text
> binlens pe dos samples/pe/x64/mathlib.dll
00000000      2    e_magic = 0x5A4D "MZ"
0000003C      4    e_lfanew = 0xF8 (248)
000000F8      4    PEシグネチャ
000000F8      4      Signature = 0x4550 "PE\0\0"
```

（出力は抜粋）

```text
> binlens pe rich samples/pe/x64/mathlib.dll
00000080     68  Richヘッダー（非公開） = XORキー 0xFE5BC986
00000090      8    項目 = 製品ID 0x0093, ビルド 30729, 個数 2
00000098      8    項目 = 製品ID 0x0101, ビルド 36815, 個数 2
000000A0      8    項目 = 製品ID 0x0101, ビルド 33145, 個数 3
000000A8      8    項目 = 製品ID 0x0001, ビルド 0, 個数 27
000000B0      8    項目 = 製品ID 0x0103, ビルド 36815, 個数 2
000000B8      8    項目 = 製品ID 0x0104, ビルド 36815, 個数 8
000000C0      8    項目 = 製品ID 0x0105, ビルド 36815, 個数 12
000000C8      8    項目 = 製品ID 0x0105, ビルド 37032, 個数 1
000000D0      8    項目 = 製品ID 0x0100, ビルド 37032, 個数 1
000000D8      8    項目 = 製品ID 0x0102, ビルド 37032, 個数 1
```

`llvm-readobj`もDOSヘッダーを表示できます。

```text
> llvm-readobj --file-headers samples/pe/x64/mathlib.dll
  Magic: MZ
  AddressOfNewExeHeader: 248
```

（出力は抜粋）

248は`0xF8`です。一致しました。

`製品ID 0x0102`のビルド37032は、第2章の表にあるMSVC 14.52.37025と近い値です。同じ世代のツールの番号だと推測できますが、対応表は公開されていません。

**`src/Binlens.Tests/PeHeaderTests.cs`**

```csharp
// 第8章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeHeaderTests
{
    private static readonly byte[] Dll = SampleFiles.Read("pe/x64/mathlib.dll");

    [Fact]
    public void 正常なファイルに診断は出ない()
    {
        var file = new PeFile(Dll);
        Assert.NotNull(file.Dos);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 範囲外を指すe_lfanewは診断になる()
    {
        var file = new PeFile(SampleFiles.Patch(Dll, 0x3C, 0xF0, 0xFF, 0xFF, 0xFF));
        Assert.Null(file.Dos);
        Assert.NotEmpty(file.Diagnostics.Items);
    }

    [Fact]
    public void Richヘッダーがなくても問題ではない()
    {
        var file = new PeFile(File.ReadAllBytes(typeof(PeFile).Assembly.Location));
        Assert.Null(file.Rich);
        Assert.Empty(file.Diagnostics.Items);
    }
}
```

3つ目のテストは、テストの対象である`Binlens.Core.dll`自身を読んでいます。C#のコンパイラーが作ったPEには、Richヘッダーがありません。

```text
> dotnet test src/Binlens.Tests
成功: 28、失敗: 0、スキップ: 0
```

## 壊してみる

`e_lfanew`を`0x7F000000`に変えます。**予想**：ファイルの外を指すので、PEシグネチャを読めないという診断が出ます。

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x3C "00 00 00 7F"
```

元の値は`F8 00 00 00`です。

```text
> binlens pe dos patched.bin
この情報はファイルに含まれていません
診断 [0x7F000000] PEシグネチャ: 4バイト必要ですが、範囲（0x9400バイト）に収まりません
```

「PEではない」ではなく「`0x7F000000`にあるはずのシグネチャが範囲外」とわかります。壊れた場所の見当がつきます。

## まとめ

- PEは、DOSプログラムの後ろに続く形で始まります。
- Windowsが使うのは`e_magic`と`e_lfanew`の2つだけです。
- Richヘッダーは非公開の構造で、ローダーは読みません。

## 演習

1. **基本**：`samples/pe/arm64/app.exe`の`e_lfanew`と、その位置にある4バイトを確かめてください。
2. **応用**：`mathlib.dll`の`0x90`の8バイトを鍵で復号し、`binlens`の最初の項目と一致するか計算してください。
3. **発展**：`e_lfanew`が`0x20`で、DOSヘッダーの内側にPEシグネチャがあるファイルは、`binlens`ではどう扱われるでしょうか。

<details>
<summary>解答例</summary>

1. 環境によって値は違いますが、その位置には必ず`50 45 00 00`があります。
2. `8F B1 C8 FE`と`86 C9 5B FE`のXORは`09 78 93 00`で、`0x00937809`です。上位16ビットが製品ID`0x0093`、下位が`0x7809`＝30729です。次の`84 C9 5B FE`は`02 00 00 00`になり、個数2です。
3. 範囲内で印も正しければ、そのまま受け入れます。DOSヘッダーと重なること自体は、PE Formatでは禁止されていません。極端に小さなPEを作る試みでは、実際にヘッダーを重ねる手法が知られています。

</details>

## 次の章へ

入口に着きました。次は、このファイルがどのCPU向けで、EXEなのかDLLなのかを読み取ります。

## 参照した情報源

- Microsoft Learn「PE Format」MS-DOS Stub、Signature https://learn.microsoft.com/windows/win32/debug/pe-format#ms-dos-stub-image-only
- Windows SDK `winnt.h`（`IMAGE_DOS_HEADER`）

## 要確認

- Richヘッダーの製品IDと実際のツールの対応は、公開資料がないため確認できません。
