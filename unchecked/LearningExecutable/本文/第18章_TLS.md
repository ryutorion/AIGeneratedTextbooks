# 第18章 TLS

## この章の問い

スレッドごとの変数は、どう用意されるのでしょうか。また、エントリーポイントより先に動くコードはあるのでしょうか。

変数の**初期値のひな型**がファイルにあり、スレッドを作るたびに複製されます。そして、エントリーポイントより先に呼ばれる**TLSコールバック**も、同じ場所に登録されています。

## 手で読む

TLSは**thread-local storage**の略です。`mathlib.dll`のTLSディレクトリは、ファイルの`0x6BA0`にあります。

`samples/pe/x64/mathlib.dll`の0x6BA0から

```text
00006BA0  00 D0 00 80 01 00 00 00  08 D2 00 80 01 00 00 00  ................
00006BB0  E0 91 00 80 01 00 00 00  48 74 00 80 01 00 00 00  ........Ht......
00006BC0  00 00 00 00 00 00 30 00                           ......0.
```

| 位置 | 値 |
|---|---|
| `0x6BA0` | `0x18000D000` |
| `0x6BA8` | `0x18000D208` |
| `0x6BB0` | `0x1800091E0` |
| `0x6BB8` | `0x180007448` |

`0x180000000`台の大きな値です。RVAではなく**VA**だとわかります。VAなので、置き場所が変われば直す必要があります。第16章の再配置の一覧に`0x7FA0`付近が並んでいたのは、このためです。

4つ目から`ImageBase`を引くと`0x7448`で、ファイルでは`0x6048`です。

`samples/pe/x64/mathlib.dll`の0x6048から

```text
00006048  10 1A 00 80 01 00 00 00  00 00 00 00 00 00 00 00  ................
```

`0x180001A10`の1つだけがあり、次は0です。これがコールバックの一覧です。

## 仕様を読む

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 8 | `StartAddressOfRawData` | 初期値のひな型の先頭（VA） |
| 0x08 | 8 | `EndAddressOfRawData` | ひな型の終わり（VA） |
| 0x10 | 8 | `AddressOfIndex` | このDLLに割り当てられた番号を書き込む場所（VA） |
| 0x18 | 8 | `AddressOfCallBacks` | コールバックの一覧（VA）。0で終わる |
| 0x20 | 4 | `SizeOfZeroFill` | ひな型のあとに続く、0の領域のサイズ |
| 0x24 | 4 | `Characteristics` | アラインメントの指定 |

32ビット版では、最初の4つが4バイトになり、全体で24バイトです。すべて**ローダーが読みます**。

```text
ファイル                       メモリ
.tls ひな型 ──複製──→ スレッド1の変数
              └─複製──→ スレッド2の変数
AddressOfIndex ←── ローダーが番号を書き込む
```

### 先に動くコード

コールバックは、プロセスの開始時、スレッドの開始時と終了時などに呼ばれます。最初の呼び出しは、**エントリーポイントより前**です。

このため、「プログラムはエントリーポイントから始まる」という理解だけでは、見落としが生じます。不審なファイルを調べるときに、TLSコールバックの有無を必ず確かめるのは、このためです。

## 実装する

**`src/Binlens.Core/Pe/PeFile.Tls.cs`**

```csharp
// 第18章 TLSディレクトリ
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    /// <summary>VAからImageBaseを引いてRVAにする。範囲外なら null。</summary>
    public uint? VaToRva(ulong va) =>
        Optional is { } o && va >= o.ImageBase && va - o.ImageBase <= uint.MaxValue
            ? (uint)(va - o.ImageBase) : null;

    private static string DescribeVa(ulong va) => va == 0 ? "（なし）" : "（VA）";

    public Node? Tls => field ??= ReadTls();

    private Node? ReadTls()
    {
        if (Directory(DirectoryKind.Tls) is not { } dir || Optional is null) return null;
        bool is64 = Optional.Is64;
        if (OpenRva(dir.Address, is64 ? 40 : 24, "TLSディレクトリ") is not { } r) return null;
        ulong start = r.Native("StartAddressOfRawData", is64, DescribeVa);
        ulong end = r.Native("EndAddressOfRawData", is64, DescribeVa);
        r.Native("AddressOfIndex", is64, DescribeVa);
        ulong callbacks = r.Native("AddressOfCallBacks", is64, DescribeVa);
        r.U32("SizeOfZeroFill");
        r.U32("Characteristics");

        if (start != 0 && VaToRva(start) is { } dataRva && end >= start
            && MapRva(dataRva, "TLSの初期値") is >= 0 and var dataAt
            && _view.Contains(dataAt, ByteView.ToOffset(end - start)))
            r.Node.Add(new Node("初期値のひな型", dataAt, (long)(end - start)));

        if (callbacks == 0) return r.Node;
        if (VaToRva(callbacks) is not { } rva || MapRva(rva, "TLSコールバック") is not (>= 0 and var at))
            return r.Node;
        int size = is64 ? 8 : 4;
        for (int i = 0; _view.ReadUInt(at + i * size, size, "TLSコールバック") is { } va and not 0; i++)
            r.Node.Add(new Node($"コールバック[{i}]", at + i * size, size, $"VA 0x{va:X}"));
        return r.Node;
    }
}
```

`VaToRva`は、VAから`ImageBase`を引く関数です。`ImageBase`より小さい値では引き算が負になるので、`null`を返します。この関数は、第22章と第26章でも使います。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -37,4 +37,5 @@
         new("pe relocs", "ベース再配置", PeCommand.Of(f => f.Relocations?.Node)),
         new("pe resources", "リソース", PeCommand.Of(f => f.Resources)),
+        new("pe tls", "TLS", PeCommand.Of(f => f.Tls)),
     ];
 
```

## 確かめる

```text
> binlens pe tls samples/pe/x64/mathlib.dll
00006BA0     28  TLSディレクトリ
00006BA0      8    StartAddressOfRawData = 0x18000D000 （VA）
00006BA8      8    EndAddressOfRawData = 0x18000D208 （VA）
00006BB0      8    AddressOfIndex = 0x1800091E0 （VA）
00006BB8      8    AddressOfCallBacks = 0x180007448 （VA）
00006BC0      4    SizeOfZeroFill = 0x0
00006BC4      4    Characteristics = 0x300000 (3145728)
00008C00    208    初期値のひな型
00006048      8    コールバック[0] = VA 0x180001A10
```

```text
> dumpbin /nologo /tls samples/pe/x64/mathlib.dll
    000000018000D000 Start of raw data
    000000018000D208 End of raw data
    00000001800091E0 Address of index
    0000000180007448 Address of callbacks
                   0 Size of zero fill
    TLS Callbacks
          0000000180001A10
```

（出力は抜粋）

ソースの`mathlib.cpp`に`thread_local`の変数があり、それを使うためのコードを含めて、コンパイラーがこの表を作りました。

**`src/Binlens.Tests/PeTlsTests.cs`**

```csharp
// 第18章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeTlsTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll")]
    [InlineData("pe/x86/mathlib.dll")]
    public void コールバックが1つ以上ある(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.Contains(file.Tls!.Children, n => n.Name.StartsWith("コールバック"));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void ImageBaseより小さいVAは変換できない() =>
        Assert.Null(new PeFile(SampleFiles.Read("pe/x64/mathlib.dll")).VaToRva(0x1000));
}
```

```text
> dotnet test src/Binlens.Tests
成功: 60、失敗: 0、スキップ: 0
```

## 壊してみる

コールバックの一覧の1つ目を0にします。**予想**：0は終わりの印なので、コールバックが1つもないことになります。診断は出ません。

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x6048 "00 00 00 00 00 00 00 00"
```

元の値は`10 1A 00 80 01 00 00 00`です。

```text
> binlens pe tls patched.bin
00006BA0     28  TLSディレクトリ
00006BA0      8    StartAddressOfRawData = 0x18000D000 （VA）
00006BA8      8    EndAddressOfRawData = 0x18000D208 （VA）
00006BB0      8    AddressOfIndex = 0x1800091E0 （VA）
00006BB8      8    AddressOfCallBacks = 0x180007448 （VA）
00006BC0      4    SizeOfZeroFill = 0x0
00006BC4      4    Characteristics = 0x300000 (3145728)
00008C00    208    初期値のひな型
```

書式としては正しい「空の一覧」です。ただし、もしこのDLLを実行すれば、初期化されない変数が残るでしょう。

## まとめ

- TLSディレクトリは、初期値のひな型とコールバックの一覧を指します。
- フィールドはVAで書かれています。
- コールバックは、エントリーポイントより先に呼ばれます。

## 演習

1. **基本**：ひな型のサイズを、2つのVAから求めてください。
2. **応用**：`AddressOfIndex`の指すRVA `0x91E0`は、ファイルのどこにありますか。
3. **発展**：`app.exe`のように、TLSディレクトリを持たないファイルが多いのはなぜですか。

<details>
<summary>解答例</summary>

1. `0x18000D208 - 0x18000D000 = 0x208`バイトです。
2. `.data`の中で、`0x7BE0`です。
3. `thread_local`の変数を使わないプログラムには不要だからです。`TlsAlloc`関数で実行時に確保する方法もあり、その場合もディレクトリはできません。

</details>

## 次の章へ

次に読むのは、例外が起きたときに、関数の呼び出しをさかのぼるための情報です。

## 参照した情報源

- Microsoft Learn「PE Format」The .tls Section https://learn.microsoft.com/windows/win32/debug/pe-format#the-tls-section
