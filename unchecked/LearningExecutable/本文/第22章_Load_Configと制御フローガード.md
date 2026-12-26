# 第22章 Load Configと制御フローガード

## この章の問い

安全機能の設定は、どこに書かれているのでしょうか。

**Load Config**という構造体です。Windowsに新しい安全機能が加わるたびに、末尾へフィールドが足されてきました。

## 手で読む

`samples/pe/x64/mathlib.dll`の0x64B0から

```text
000064B0  40 01 00 00 00 00 00 00  00 00 00 00 00 00 00 00  @...............
```

先頭の`0x140`（320）は、**この構造体自身のサイズ**です。版の番号ではなくサイズで、どこまでのフィールドがあるかを示します。

`0x80`バイト目から、制御フローガードの情報があります。

`samples/pe/x64/mathlib.dll`の0x6530から

```text
00006530  00 C0 00 80 01 00 00 00  08 00 00 00 00 00 00 00  ................
00006540  00 45 01 10 00 00 00 00                           .E......
```

| 位置 | 値 | 意味 |
|---|---|---|
| `0x6530` | `0x18000C000` | 関数の表のVA |
| `0x6538` | 8 | 関数の個数 |
| `0x6540` | `0x10014500` | フラグ |

表はRVA `0xC000`、ファイルでは`0x8A00`です。

`samples/pe/x64/mathlib.dll`の0x8A00から

```text
00008A00  20 10 00 00 00 F0 11 00  00 02 10 12 00 00 00 90   ...............
00008A10  13 00 00 02 30 14 00 00  00 10 1A 00 00 00 70 1A  ....0.........p.
00008A20  00 00 00 20 33 00 00 00                           ... 3...
```

RVAが4バイトなら、8個で32バイトのはずです。ところが`20 10 00 00`の次は`00`、その次から`F0 11 00 00`です。**1件が5バイト**あります。余分な1バイトの長さは、フラグの最上位4ビット（`0x1…`の1）に書かれています。

## 仕様を読む

### 制御フローガード

**制御フローガード**（Control Flow Guard、CFG）は、攻撃者に関数ポインターを書き換えられても、好きな場所へは飛べないようにする仕組みです。

```text
関数ポインター経由の呼び出し
   ↓
検査：行き先は、CFG関数表に載っている関数の先頭か？
   ├─ はい → 呼び出す
   └─ いいえ → プロセスを終了する
```

表を読むのはローダーです。起動時に、実行中の検査に使いやすい形へ変換します。

### 主なフィールド

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `Size` | この構造体のサイズ |
| 0x04 | 4 | `TimeDateStamp` | 日時。ふつう0 |
| 0x58 | 8 | `SecurityCookie` | スタックの破壊を検出する値の場所（VA） |
| 0x70 | 8 | `GuardCFCheckFunctionPointer` | 検査用の関数を指すポインターの場所（VA） |
| 0x80 | 8 | `GuardCFFunctionTable` | 関数の表（VA） |
| 0x88 | 8 | `GuardCFFunctionCount` | 関数の個数 |
| 0x90 | 4 | `GuardFlags` | CFGの設定。最上位4ビットは表の1件の追加バイト数 |
| 0xC0 | 8 | `DynamicValueRelocTable` | 動的再配置の場所（古い方式） |
| 0xC8 | 8 | `CHPEMetadataPointer` | Arm64ECなどの情報（第26章） |
| 0xE0 | 4 | `DynamicValueRelocTableOffset` | 動的再配置の場所（新しい方式。第26章） |
| 0x108 | 8 | `GuardEHContinuationTable` | 例外処理後に戻ってよい場所の表 |

すべて**ローダーが読みます**。

### サイズを尊重する

古いファイルには、後から足されたフィールドがありません。逆に、将来のファイルには、今の仕様にないフィールドがあるでしょう。どちらも異常ではありません。

- 書かれたサイズより先は読まず、値は0とみなします。
- 知らない余りは、「未知」として残します。

## 実装する

**`src/Binlens.Core/Pe/PeFile.LoadConfig.cs`**

```csharp
// 第22章 Load Config
namespace Binlens.Core.Pe;

public sealed record PeLoadConfig(Node Node, IReadOnlyDictionary<string, ulong> Values)
{
    /// <summary>ファイルの版が古くて存在しないフィールドは0として扱う。</summary>
    public ulong this[string name] => Values.GetValueOrDefault(name);
}

public sealed partial class PeFile
{
    // 数字はバイト数、N はポインターサイズ（32ビット版で4、64ビット版で8）、V はVAを持つ N。
    private const string LoadConfigLayout =
        "4 Size,4 TimeDateStamp,2 MajorVersion,2 MinorVersion,4 GlobalFlagsClear,4 GlobalFlagsSet," +
        "4 CriticalSectionDefaultTimeout,N DeCommitFreeBlockThreshold,N DeCommitTotalFreeThreshold," +
        "V LockPrefixTable,N MaximumAllocationSize,N VirtualMemoryThreshold,{0}," +
        "2 CSDVersion,2 DependentLoadFlags,V EditList,V SecurityCookie,V SEHandlerTable,N SEHandlerCount," +
        "V GuardCFCheckFunctionPointer,V GuardCFDispatchFunctionPointer,V GuardCFFunctionTable," +
        "N GuardCFFunctionCount,4 GuardFlags,2 CodeIntegrity.Flags,2 CodeIntegrity.Catalog," +
        "4 CodeIntegrity.CatalogOffset,4 CodeIntegrity.Reserved,V GuardAddressTakenIatEntryTable," +
        "N GuardAddressTakenIatEntryCount,V GuardLongJumpTargetTable,N GuardLongJumpTargetCount," +
        "V DynamicValueRelocTable,V CHPEMetadataPointer,V GuardRFFailureRoutine," +
        "V GuardRFFailureRoutineFunctionPointer,4 DynamicValueRelocTableOffset," +
        "2 DynamicValueRelocTableSection,2 Reserved2,V GuardRFVerifyStackPointerFunctionPointer," +
        "4 HotPatchTableOffset,4 Reserved3,V EnclaveConfigurationPointer,V VolatileMetadataPointer," +
        "V GuardEHContinuationTable,N GuardEHContinuationCount,V GuardXFGCheckFunctionPointer," +
        "V GuardXFGDispatchFunctionPointer,V GuardXFGTableDispatchFunctionPointer," +
        "V CastGuardOsDeterminedFailureMode,V GuardMemcpyFunctionPointer,V UmaFunctionPointers";

    private static readonly Func<ulong, string> GuardFlagNames = Names.Flags(
        (0x100, "CF_INSTRUMENTED"), (0x400, "CF_FUNCTION_TABLE_PRESENT"), (0x800, "SECURITY_COOKIE_UNUSED"),
        (0x1000, "PROTECT_DELAYLOAD_IAT"), (0x2000, "DELAYLOAD_IAT_IN_ITS_OWN_SECTION"),
        (0x4000, "CF_EXPORT_SUPPRESSION_INFO_PRESENT"), (0x10000, "CF_LONGJUMP_TABLE_PRESENT"),
        (0x400000, "EH_CONTINUATION_TABLE_PRESENT"));

    public PeLoadConfig? LoadConfig => field ??= ReadLoadConfig();

    private PeLoadConfig? ReadLoadConfig()
    {
        if (Directory(DirectoryKind.LoadConfig) is not { } dir || Optional is null) return null;
        bool is64 = Optional.Is64;
        if (MapRva(dir.Address, "Load Config") is not (>= 0 and var at)) return null;
        // 大きさは構造体自身の先頭に書かれている。知っているフィールドより短くても長くてもよい。
        if (_view.ReadUInt(at, 4, "Load ConfigのSize") is not { } size) return null;
        if (StructReader.Open(_view, at, (long)size, "Load Config") is not { } r) return null;
        // この2つのフィールドは、32ビット版と64ビット版で順序が入れ替わる。
        string layout = LoadConfigLayout.Replace("{0}", is64
            ? "N ProcessAffinityMask,4 ProcessHeapFlags" : "4 ProcessHeapFlags,N ProcessAffinityMask");
        var values = new Dictionary<string, ulong>();
        foreach (string item in layout.Split(','))
        {
            string name = item[2..];
            int width = item[0] is 'N' or 'V' ? (is64 ? 8 : 4) : item[0] - '0';
            if (r.Remaining < width) break; // この版のファイルには、ここから先がない
            values[name] = width switch
            {
                2 => r.U16(name).Value,
                4 => r.U32(name, name == "GuardFlags" ? v => GuardFlagNames(v & 0x0FFFFFFF)
                    + $"（1件 {4 + (v >> 28)}バイト）" : item[0] == 'V' ? DescribeVa : null).Value,
                _ => r.U64(name, item[0] == 'V' ? DescribeVa : null).Value,
            };
        }
        if (r.Remaining > 0) r.Bytes("未知の後続フィールド", (int)r.Remaining);
        var config = new PeLoadConfig(r.Node, values);
        ReadGuardTable(config);
        return config;
    }

    /// <summary>制御フローガードが、間接呼び出しの行き先として認める関数の表。</summary>
    private void ReadGuardTable(PeLoadConfig config)
    {
        ulong table = config["GuardCFFunctionTable"];
        if (table == 0 || VaToRva(table) is not { } rva) return;
        int extra = (int)(config["GuardFlags"] >> 28);
        long size = ByteView.TableSize(config["GuardCFFunctionCount"], 4 + extra);
        if (OpenRva(rva, size, "CFG関数表") is not { } r) return;
        r.Node.Value = $"{config["GuardCFFunctionCount"]}関数";
        for (int i = 0; r.Remaining > 0; i++)
        {
            r.U32($"[{i}]", _ => "（RVA）");
            for (int e = 0; e < extra; e++) r.U8("Flags");
        }
        config.Node.Add(r.Node);
    }
}
```

フィールドが約50個あるので、`幅 名前`の一覧を文字列で書き、順に読みます。`N`は、32ビット版で4、64ビット版で8バイトになる幅です。

2つのフィールドだけ、32ビット版と64ビット版で順序が違います。`winnt.h`の定義に従い、`{0}`の部分で切り替えています。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -40,4 +40,5 @@
         new("pe unwind", "例外情報", PeCommand.Of(f => f.Unwind)),
         new("pe debug", "デバッグ情報", PeCommand.Of(f => f.Debug?.Node)),
+        new("pe loadconfig", "Load Config", PeCommand.Of(f => f.LoadConfig?.Node)),
     ];
 
```

## 確かめる

```text
> binlens pe loadconfig samples/pe/x64/mathlib.dll
000064B0      4    Size = 0x140 (320)
000064E0      8    MaximumAllocationSize = 0x0
00006508      8    SecurityCookie = 0x180009040 （VA）
00006520      8    GuardCFCheckFunctionPointer = 0x18000E000 （VA）
00006528      8    GuardCFDispatchFunctionPointer = 0x18000E020 （VA）
00006530      8    GuardCFFunctionTable = 0x18000C000 （VA）
00006538      8    GuardCFFunctionCount = 0x8
00006540      4    GuardFlags = 0x10014500 CF_INSTRUMENTED | CF_FUNCTION_TABLE_PRESENT | CF_EXPORT_SUPPRESSION_INFO_PRESENT | CF_LONGJUMP_TABLE_PRESENT（1件 5バイト）
00008A00     28    CFG関数表 = 8関数
00008A00      4      [0] = 0x1020 （RVA）
00008A05      4      [1] = 0x11F0 （RVA）
00008A0A      4      [2] = 0x1210 （RVA）
00008A0F      4      [3] = 0x1390 （RVA）
00008A14      4      [4] = 0x1430 （RVA）
00008A19      4      [5] = 0x1A10 （RVA）
00008A1E      4      [6] = 0x1A70 （RVA）
00008A23      4      [7] = 0x3320 （RVA）
```

（出力は抜粋）

```text
> dumpbin /nologo /loadconfig samples/pe/x64/mathlib.dll
            00000140 size
    0000000180009040 Security Cookie
    000000018000E000 Guard CF address of check-function pointer
    000000018000E020 Guard CF address of dispatch-function pointer
    000000018000C000 Guard CF function table
                   8 Guard CF function count
            10014500 Guard Flags
                       CF instrumented
                       FID table present
                       Export suppression info present
                       Long jump target table present
    0000000000000000 Guard CF address taken IAT entry table
                   0 Guard CF address taken IAT entry count
    0000000000000000 Guard CF long jump target table
                   0 Guard CF long jump target count
    Guard CF Function Table
```

（出力は抜粋）

表の`0x1390`は`Add`、`0x11F0`は名前のない関数です。どちらも第15章で見た公開関数で、追加の1バイトは`2`です。

**`src/Binlens.Tests/PeLoadConfigTests.cs`**

```csharp
// 第22章
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class PeLoadConfigTests
{
    [Theory]
    [InlineData("pe/x64/mathlib.dll")]
    [InlineData("pe/x86/mathlib.dll")]
    public void 制御フローガードの表がある(string path)
    {
        var file = new PeFile(SampleFiles.Read(path));
        Assert.NotEqual(0u, file.LoadConfig!["GuardCFFunctionCount"]);
        Assert.Contains(file.LoadConfig.Node.Children, n => n.Name == "CFG関数表");
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 古い版の短い構造体も読める()
    {
        byte[] data = SampleFiles.Read("pe/x64/mathlib.dll");
        long at = new PeFile(data).LoadConfig!.Node.Offset;
        var file = new PeFile(SampleFiles.Patch(data, at, 0x70, 0, 0, 0)); // SEHandlerCountまで
        Assert.NotEqual(0u, file.LoadConfig!["SecurityCookie"]);
        Assert.Equal(0u, file.LoadConfig["GuardFlags"]);
        Assert.Empty(file.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 68、失敗: 0、スキップ: 0
```

## 壊してみる

`Size`を`0x140`から`0x70`に変えます。**予想**：CFGより前のフィールドで終わる、古い版のファイルに見えます。CFGの情報はすべて消え、診断は出ません。

```powershell
.\samples\patch.ps1 samples/pe/x64/mathlib.dll 0x64B0 "70 00 00 00"
```

元の値は`40 01 00 00`です。

```text
> binlens pe loadconfig patched.bin
000064B0     70  Load Config
000064B0      4    Size = 0x70 (112)
000064E0      8    MaximumAllocationSize = 0x0
00006508      8    SecurityCookie = 0x180009040 （VA）
00006510      8    SEHandlerTable = 0x0 （なし）
00006518      8    SEHandlerCount = 0x0
```

（出力は抜粋）

## まとめ

- Load Configは、自分のサイズを先頭に持つ、伸びていく構造体です。
- CFGの関数表は、間接呼び出しの行き先として認める関数の一覧です。
- 表の1件のサイズは、フラグの最上位4ビットで決まります。

## 演習

1. **基本**：`0x10014500`を、フラグのビットに分解してください。
2. **応用**：表の1件が5バイトのとき、関数表の後ろに詰め物はありますか。セクションのサイズと比べてください。
3. **発展**：ファイルサイズを変えずにCFGを無効にするには、どのフィールドを書き換えればよいでしょうか。その変更は、どうすれば検出できますか。

<details>
<summary>解答例</summary>

1. 最上位の`1`が追加バイト数、残りは`0x10000 + 0x4000 + 0x400 + 0x100`です。それぞれの名前は、`binlens`の出力で確かめられます。
2. 表は40バイトで、`.gfids`の`VirtualSize`は`0x180`です。表のあとに、別のデータか詰め物が続きます。
3. オプショナルヘッダーの`DllCharacteristics`から`GUARD_CF`を消す方法が考えられます。署名されたファイルなら、次の章で見るハッシュの照合で検出できます。

</details>

## 次の章へ

ここまでの「壊してみる」では、書き換えても気づかれないことが何度もありました。改ざんを検出する仕組みが、次の章の署名です。

## 参照した情報源

- Microsoft Learn「PE Format」The Load Configuration Structure https://learn.microsoft.com/windows/win32/debug/pe-format#the-load-configuration-structure-image-only
- Microsoft Learn「PE Metadata」（CFGの関数表とフラグ） https://learn.microsoft.com/windows/win32/secbp/pe-metadata
- Windows SDK `winnt.h`（`IMAGE_LOAD_CONFIG_DIRECTORY64`）
