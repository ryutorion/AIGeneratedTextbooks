# 第23章 証明書とAuthenticode署名

## この章の問い

署名は、ファイルのどの部分を保護しているのでしょうか。

**ファイル全体から、3か所を除いた部分**です。除くのは、チェックサム、証明書のディレクトリ項目、そして証明書テーブルそのものです。署名を書き込むと変わる場所なので、除かないと計算できません。

## 手で読む

自作のサンプルには署名がないので、.NETとともに配布されるMicrosoftの`coreclr.dll`を読みます。

`samples/cs/win-x64/coreclr.dll`の0x1B0から

```text
000001B0  00 42 46 00 28 27 00 00                           .BF.('..
```

データディレクトリの4番です。`0x464200`と`0x2728`が得られます。ここで第11章の注意を思い出してください。**これはRVAではなく、ファイルオフセットです。** 変換せずに、そのまま進みます。

`samples/cs/win-x64/coreclr.dll`の0x464200から

```text
00464200  28 27 00 00 00 02 02 00  30 82 27 18 06 09 2A 86  ('......0.'...*.
00464210  48 86 F7 0D 01 07 02 A0  82 27 09 30 82 27 05 02  H........'.0.'..
```

| 位置 | 値 | 意味 |
|---|---|---|
| `0x464200` | `0x2728` | この項目のサイズ |
| `0x464204` | `0x0200` | 版2.0 |
| `0x464206` | `0x0002` | PKCS #7形式 |

`0x464208`の`30 82`からが、署名の本体です。

## 仕様を読む

### 証明書テーブル

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `dwLength` | この8バイトも含めたサイズ |
| 0x04 | 2 | `wRevision` | 版。ふつう`0x0200` |
| 0x06 | 2 | `wCertificateType` | 種類。Authenticodeでは2 |

複数の項目が並ぶこともあり、次の項目は8バイト境界から始まります。

### 署名の中身

本体は**DER**という書式です。DERは、**タグ、長さ、中身**の組を入れ子にします。

- `30 82 27 1B`のように、`30`は「並び」を表すタグです。
- 長さが128以上のときは、`82`のように「後ろの2バイトが長さ」と書きます。この長さは**ビッグエンディアン**です。

```text
PKCS #7 SignedData
├─ SpcIndirectDataContent
│   └─ ハッシュの方式、ファイルのハッシュ ← 照合するのはここ
├─ 証明書（署名者と発行者）
└─ 署名者の情報（上のハッシュなどに対する署名）
```

### 3つの確認

署名の検証には、3つの段階があります。

1. **ファイルのハッシュが、署名された値と一致するか。** 改ざんがないこと。
2. **署名が、証明書の公開鍵で正しく検証できるか。** 1の値が本物であること。
3. **証明書が、信頼できる発行者につながるか。** 署名者が確かであること。

この章で実装するのは**1だけ**です。`binlens`が「一致」と表示しても、信頼できるファイルだという意味ではありません。2と3は、Windowsの機能に任せます。

### ハッシュの範囲

```text
┌─────────────────────────┐
│ 先頭 〜 CheckSumの手前  │ 計算する
│ CheckSum（4）           │ ×除く
│ 〜 ディレクトリ4の手前  │ 計算する
│ ディレクトリ4（8）      │ ×除く
│ 〜 証明書テーブルの手前 │ 計算する
│ 証明書テーブル          │ ×除く
│ 残り（あれば）          │ 計算する
└─────────────────────────┘
```

## 実装する

### 段階1：DERを読む

**`src/Binlens.Core/Pe/Der.cs`**

```csharp
// 第23章 DER（ASN.1の符号化規則）の最小限の読み取り
namespace Binlens.Core.Pe;

/// <summary>タグ、長さ、中身でできた1要素。中身も同じ形の要素の並びになりうる。</summary>
public sealed record DerItem(byte Tag, long Start, long Length)
{
    /// <summary>位置 at にある要素を読む。end を超える要素は不正とする。</summary>
    public static DerItem? Read(ByteView view, long at, long end)
    {
        if (view.ReadUInt(at, 1, "DERのタグ") is not { } tag) return null;
        if (view.ReadUInt(at + 1, 1, "DERの長さ") is not { } length) return null;
        long start = at + 2;
        if (length >= 0x80) // 長い形式：下位7ビットが、長さを表すバイト数
        {
            int bytes = (int)(length & 0x7F);
            if (bytes is 0 or > 4 || !view.TryGet(start, bytes, "DERの長さ", out var raw))
            {
                view.Report(at, "DER", "扱えない長さの形式です");
                return null;
            }
            length = 0;
            foreach (byte b in raw) length = length << 8 | b;
            start += bytes;
        }
        if ((long)length > end - start) { view.Report(at, "DER", "要素が親の範囲を超えています"); return null; }
        return new DerItem((byte)tag, start, (long)length);
    }

    public List<DerItem> Children(ByteView view)
    {
        var items = new List<DerItem>();
        for (long at = Start; at < Start + Length;)
        {
            if (Read(view, at, Start + Length) is not { } item) break;
            items.Add(item);
            at = item.Start + item.Length;
        }
        return items;
    }

    /// <summary>添字をたどって子孫の要素を得る。途中で足りなければ null。</summary>
    public DerItem? Descend(ByteView view, params int[] path)
    {
        DerItem? item = this;
        foreach (int index in path)
            item = item?.Children(view).ElementAtOrDefault(index);
        return item;
    }
}
```

必要な部分をたどるだけの、小さな読み取り器です。子の要素が親の範囲を超えないことを、必ず確かめます。

### 段階2：照合する

**`src/Binlens.Core/Pe/PeFile.Signature.cs`**

```csharp
// 第23章 Authenticode署名の構造とハッシュの照合
using System.Security.Cryptography;

namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    public Node? Signature => field ??= ReadSignature();

    private Node? ReadSignature()
    {
        if (Directory(DirectoryKind.Certificate) is not { } dir) return null;
        // このディレクトリだけはRVAではない。MapRvaを通さず、そのまま使う。
        if (!_view.TryGet(dir.Address, dir.Size, "証明書テーブル", out _)) return null;
        var node = new Node("証明書テーブル", dir.Address, dir.Size);
        long end = (long)dir.Address + dir.Size;
        for (long at = dir.Address; at + 8 <= end;)
        {
            if (StructReader.Open(_view, at, 8, "WIN_CERTIFICATE") is not { } r) break;
            uint length = r.U32("dwLength");
            r.U16("wRevision", Names.Of((0x100, "1.0"), (0x200, "2.0")));
            ushort type = r.U16("wCertificateType", Names.Of((1, "X.509"), (2, "PKCS #7 SignedData")));
            node.Add(r.Node);
            if (length < 8 || length > end - at)
            {
                _view.Report(at, "WIN_CERTIFICATE", $"dwLength 0x{length:X}が証明書テーブルに収まりません");
                break;
            }
            if (type == 2) CompareDigest(at + 8, at + length, dir, r.Node);
            at += (length + 7L) & ~7L; // 次の項目は8バイト境界から始まる
        }
        return node;
    }

    private void CompareDigest(long start, long end, DataDirectory dir, Node node)
    {
        // ContentInfo → [0] → SignedData → contentInfo → [0] → SpcIndirectDataContent → DigestInfo
        DerItem? digestInfo = DerItem.Read(_view, start, end)?.Descend(_view, 1, 0, 2, 1, 0, 1);
        DerItem? oid = digestInfo?.Descend(_view, 0, 0);
        DerItem? digest = digestInfo?.Descend(_view, 1);
        if (oid is null || digest is null
            || !_view.TryGet(oid.Start, oid.Length, "ダイジェストのOID", out var oidBytes)
            || !_view.TryGet(digest.Start, digest.Length, "ダイジェスト", out var stored))
        {
            _view.Report(start, "PKCS #7", "署名されたハッシュを取り出せません");
            return;
        }
        HashAlgorithmName? algorithm = Convert.ToHexString(oidBytes) switch
        {
            "2B0E03021A" => HashAlgorithmName.SHA1,
            "608648016503040201" => HashAlgorithmName.SHA256,
            "608648016503040202" => HashAlgorithmName.SHA384,
            _ => null,
        };
        node.Add(new Node("署名されたハッシュ", digest.Start, digest.Length,
            $"{algorithm?.Name ?? "未対応の方式"} {Convert.ToHexString(stored)}"));
        if (algorithm is not { } name || ComputeAuthenticodeHash(name, dir) is not { } actual) return;
        node.Add("計算したハッシュ", $"{name.Name} {Convert.ToHexString(actual)}");
        node.Add("照合", stored.SequenceEqual(actual) ? "一致" : "不一致（署名後に変更されている）");
    }

    /// <summary>CheckSum、証明書のディレクトリ項目、証明書テーブルを除いた全体のハッシュ。</summary>
    private byte[]? ComputeAuthenticodeHash(HashAlgorithmName name, DataDirectory dir)
    {
        long checkSum = Optional!.CheckSumOffset;
        using var hash = IncrementalHash.CreateHash(name);
        (long From, long To)[] ranges =
        [
            (0, checkSum),
            (checkSum + 4, dir.EntryOffset),
            (dir.EntryOffset + 8, dir.Address),
            ((long)dir.Address + dir.Size, _view.Length),
        ];
        foreach (var (from, to) in ranges)
        {
            if (!_view.TryGet(from, to - from, "ハッシュの対象範囲", out var bytes)) return null;
            hash.AppendData(bytes);
        }
        return hash.GetHashAndReset();
    }
}
```

SHA-256の計算には.NETの標準ライブラリを使います。暗号の計算を自作するのは、本書の目的ではなく、危険でもあります。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -41,4 +41,5 @@
         new("pe debug", "デバッグ情報", PeCommand.Of(f => f.Debug?.Node)),
         new("pe loadconfig", "Load Config", PeCommand.Of(f => f.LoadConfig?.Node)),
+        new("pe signature", "Authenticode署名", PeCommand.Of(f => f.Signature)),
     ];
 
```

## 確かめる

```text
> binlens pe signature samples/cs/win-x64/coreclr.dll
00464200   2728  証明書テーブル
00464200      8    WIN_CERTIFICATE
00464200      4      dwLength = 0x2728 (10024)
00464204      2      wRevision = 0x200 2.0
00464206      2      wCertificateType = 0x2 PKCS #7 SignedData
00464271     20      署名されたハッシュ = SHA256 2C099DEA08A3EDB4F9C7724D95477CB5EBEB9D11EC6D8D9AF421361C695D2374
                     計算したハッシュ = SHA256 2C099DEA08A3EDB4F9C7724D95477CB5EBEB9D11EC6D8D9AF421361C695D2374
                     照合 = 一致
```

Windows自身にも検証させます。こちらは、先ほどの3つの確認をすべて行います。

```text
> pwsh -NoProfile -Command "(Get-AuthenticodeSignature samples/cs/win-x64/coreclr.dll).Status"
Valid
```

**`src/Binlens.Tests/PeSignatureTests.cs`**

```csharp
// 第23章
using Binlens.Core;
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeSignatureTests
{
    // 公式配布の.NETランタイムに含まれる、署名つきのDLL。
    private static readonly byte[] Signed =
        File.ReadAllBytes(Path.Combine(Path.GetDirectoryName(typeof(object).Assembly.Location)!, "coreclr.dll"));

    private static string Verdict(byte[] data) =>
        new PeFile(data).Signature!.Descendants().Single(n => n.Name == "照合").Value;

    [Fact]
    public void 計算したハッシュが署名と一致する() => Assert.Equal("一致", Verdict(Signed));

    [Fact]
    public void 本体を1バイト変えると一致しない()
    {
        PeSection text = new PeFile(Signed).Sections!.Items[0];
        byte[] changed = SampleFiles.Patch(Signed, text.RawPointer, (byte)(Signed[text.RawPointer] ^ 1));
        Assert.StartsWith("不一致", Verdict(changed));
    }

    [Fact]
    public void CheckSumは変えても一致する()
    {
        long at = new PeFile(Signed).Optional!.CheckSumOffset;
        Assert.Equal("一致", Verdict(SampleFiles.Patch(Signed, at, 1, 2, 3, 4)));
    }

    [Fact]
    public void 長すぎるDERの長さは診断になる()
    {
        var view = new ByteView(new byte[] { 0x30, 0x84, 0xFF, 0xFF, 0xFF, 0xFF, 0 }, Endian.Little, new Diagnostics());
        Assert.Null(DerItem.Read(view, 0, view.Length));
        Assert.NotEmpty(view.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 72、失敗: 0、スキップ: 0
```

## 壊してみる

プログラムの途中の1バイトを変えます。**予想**：ハッシュがまったく違う値になり、不一致になります。

```powershell
.\samples\patch.ps1 samples/cs/win-x64/coreclr.dll 0x1000 "FF"
```

元の値は`8B`です。

```text
> binlens pe signature patched.bin
00464271     20      署名されたハッシュ = SHA256 2C099DEA08A3EDB4F9C7724D95477CB5EBEB9D11EC6D8D9AF421361C695D2374
                     計算したハッシュ = SHA256 3057E9FD5EA2D0C470CC5EA9318FF12BF874DAFBDE9CA7F7BE0DF88A22BC19B9
                     照合 = 不一致（署名後に変更されている）
```

（出力は抜粋）

では、`CheckSum`を変えるとどうでしょうか。**予想**：計算から除かれているので、一致のままです。

```powershell
.\samples\patch.ps1 samples/cs/win-x64/coreclr.dll 0x160 "01 02 03 04"
```

元の値は`D8 BC 46 00`です。

```text
> binlens pe signature patched.bin
00464271     20      署名されたハッシュ = SHA256 2C099DEA08A3EDB4F9C7724D95477CB5EBEB9D11EC6D8D9AF421361C695D2374
                     計算したハッシュ = SHA256 2C099DEA08A3EDB4F9C7724D95477CB5EBEB9D11EC6D8D9AF421361C695D2374
                     照合 = 一致
```

（出力は抜粋）

除かれた場所の変更は、署名では検出できません。保護の範囲を知ることの大切さがわかります。

## まとめ

- 証明書テーブルの位置は、ファイルオフセットです。
- ハッシュは、書き換わる3か所を除いて計算します。
- ハッシュの一致は、検証の3段階のうちの1つにすぎません。

## 演習

1. **基本**：`30 82 01 0A`という4バイトは、何を表しますか。
2. **応用**：証明書テーブルは、ふつうファイルの末尾に置かれます。その理由を考えてください。
3. **発展**：証明書テーブルの中に、署名とは無関係なデータを足すと、ハッシュの照合はどうなりますか。

<details>
<summary>解答例</summary>

1. 並び（SEQUENCE）で、中身の長さは`0x010A`＝266バイトです。
2. ほかの部分を動かさずに、あとから付け足せるからです。
3. テーブルは計算から除かれるので、一致のままです。この性質は、実際に悪用されたことがあります。Windowsには、余分なデータを拒否する厳しい検証の設定があります。

</details>

## 次の章へ

ネイティブコードのPEを、端から端まで読みました。次は、同じ入れ物に.NETのプログラムがどう入っているかを見ます。

## 参照した情報源

- Microsoft Learn「PE Format」Appendix A: Calculating Authenticode PE Image Hash https://learn.microsoft.com/windows/win32/debug/pe-format#appendix-a-calculating-authenticode-pe-image-hash
- Microsoft Learn「PE Format」The Attribute Certificate Table https://learn.microsoft.com/windows/win32/debug/pe-format#the-attribute-certificate-table-image-only
- ITU-T X.690（DERの符号化規則） https://www.itu.int/rec/T-REC-X.690
