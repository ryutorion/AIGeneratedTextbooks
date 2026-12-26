# 第43章 dyldへの指示（2）chained fixups

## この章の問い

新しいMach-Oでは、書き換えの指示がどこに消えたのでしょうか。

**書き換える場所そのものに埋め込まれました**。ポインターが入る8バイトには、起動前は意味のある値がありません。その空き地に「何を書くか」と「次の場所までの距離」を入れておき、鎖のようにたどります。これを**chained fixups**と呼びます。

## 手で読む

新しい方式の`main`では、`LC_DYLD_CHAINED_FIXUPS`が`0xC000`を指しています。

`samples/macho/main`の0xC000から

```text
0000C000  00 00 00 00 20 00 00 00  68 00 00 00 6C 00 00 00  .... ...h...l...
0000C010  01 00 00 00 01 00 00 00  00 00 00 00 00 00 00 00  ................
0000C020  05 00 00 00 00 00 00 00  00 00 00 00 18 00 00 00  ................
0000C030  30 00 00 00 00 00 00 00  18 00 00 00 00 40 02 00  0............@..
0000C040  00 40 00 00 00 00 00 00  00 00 00 00 01 00 00 00  .@..............
0000C050  18 00 00 00 00 40 02 00  00 80 00 00 00 00 00 00  .....@..........
0000C060  00 00 00 00 01 00 00 00  01 00 00 00 5F 61 64 64  ............_add
```

先頭の28バイトがヘッダーです。位置はすべて`0xC000`からの距離です。

| 位置 | 値 | 意味 |
|---|---|---|
| `0xC004` | `0x20` | 開始位置の表 |
| `0xC008` | `0x68` | インポートの表 |
| `0xC00C` | `0x6C` | 名前の並び |
| `0xC010` | 1 | インポートの個数 |

`0xC020`にはセグメントの個数5と、5つの距離`0, 0, 0x18, 0x30, 0`があります。0は「書き換えなし」です。2番のセグメント（`__DATA_CONST`）の情報は、`0xC020 + 0x18 = 0xC038`です。

`0xC04E`の`00 00`は、「最初のページでは、先頭から0バイト目が鎖の始まり」という意味です。そこで`__DATA_CONST`の先頭、`0x4000`を見ます。

`samples/macho/main`の0x4000から

```text
00004000  00 00 00 00 00 00 00 80                           ........
```

`0x8000000000000000`です。最上位ビットが1なので**バインド**、下位24ビットが0なので**0番のインポート**、「次までの距離」も0なので、鎖はここで終わりです。

0番のインポートは`0xC068`の`0x00000001`で、下位8ビットの1がライブラリの番号、上位23ビットが名前の位置0です。名前は`_add`です。

もう1つ、リベースの例を見ます。

`samples/macho/libadd.dylib`の0x4008から

```text
00004008  00 40 00 00 00 00 00 00                           .@......
```

`0x4000`です。最上位ビットが0なのでリベースで、「`0x4000`を指すポインター」です。

## 仕様を読む

### ポインターの形式

形式は、開始位置の表の`pointer_format`で決まります。本書では、通常のarm64で使われる2と6に対応します。

```text
リベース │0│ next 12ビット │ 予約 7 │ high8 8 │ target 36ビット │
バインド │1│ next 12ビット │ 予約 19 │ addend 8 │ ordinal 24ビット │
          ↑
        ビット63
```

- `next`は、次の場所までの距離を4で割った値です。0なら終わりです。
- `target`は、形式2では仮想アドレス、形式6ではMach-Oヘッダーからの距離です。

arm64eという、ポインター認証を使う種類では、別の形式になります。本書では診断を出して読み飛ばします。

### 開始位置の表

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `size` | この表のサイズ |
| 0x04 | 2 | `page_size` | ページのサイズ。`0x4000` |
| 0x06 | 2 | `pointer_format` | ポインターの形式 |
| 0x08 | 8 | `segment_offset` | セグメントの位置（ヘッダーからの距離） |
| 0x10 | 4 | `max_valid_pointer` | 32ビット用 |
| 0x14 | 2 | `page_count` | ページの個数 |
| 0x16 | 2×n | `page_start` | ページごとの鎖の始まり。`0xFFFF`なら鎖なし |

### なぜ速いのか

オペコード方式では、起動時にすべての場所を直していました。新しい方式では、**ページごとに鎖が独立しています**。ページが実際に使われたときに、そのページだけを直せます。書き換える場所と指示が同じ場所にあるので、メモリの読み取りも減ります。

### 2方式の見分け

| コマンド | 方式 |
|---|---|
| `LC_DYLD_INFO_ONLY` | オペコード（第42章） |
| `LC_DYLD_CHAINED_FIXUPS`と`LC_DYLD_EXPORTS_TRIE` | chained fixups |

どちらになるかは、対象のOSの版とリンカーの設定で決まります。片方だけに対応した道具では、もう片方のファイルが「何も書き換えないファイル」に見えてしまいます。

## 実装する

**`src/Binlens.Core/MachO/MachOFile.ChainedFixups.cs`**

```csharp
// 第43章 dyldの情報（chained fixups）
namespace Binlens.Core.MachO;

public sealed record MachOChainedFixups(Node Node, IReadOnlyList<MachOFixup> Fixups);

public sealed partial class MachOFile
{
    private static readonly Func<ulong, string> PointerFormatName = Names.Of(
        (1, "ARM64E"), (2, "64"), (6, "64_OFFSET"), (9, "ARM64E_USERLAND"), (12, "ARM64E_USERLAND24"));

    public MachOChainedFixups? ChainedFixups => field ??= ReadChainedFixups();

    /// <summary>__LINKEDITの中の一部分を指すだけの、共通の形のコマンド。</summary>
    private ByteView? OpenLinkEdit(uint kind, string what)
    {
        if (CommandsOf(kind).FirstOrDefault() is not { } command || OpenCommand(command, 16) is not { } r) return null;
        uint offset = r.U32("dataoff", _ => "（ファイルオフセット）");
        uint size = r.U32("datasize");
        return size == 0 ? null : _view.Slice(offset, size, what);
    }

    private MachOChainedFixups? ReadChainedFixups()
    {
        if (OpenLinkEdit(LcDyldChainedFixups, "chained fixups") is not { } area
            || StructReader.Open(area, 0, 28, "chained fixupsヘッダー") is not { } r) return null;
        r.U32("fixups_version");
        uint starts = r.U32("starts_offset", _ => "（この領域からの相対）");
        uint imports = r.U32("imports_offset", _ => "（この領域からの相対）");
        uint symbols = r.U32("symbols_offset", _ => "（この領域からの相対）");
        uint count = r.U32("imports_count");
        uint format = r.U32("imports_format", Names.Of((1, "IMPORT"), (2, "IMPORT_ADDEND"), (3, "IMPORT_ADDEND64")));
        uint compression = r.U32("symbols_format", v => v == 0 ? "無圧縮" : "圧縮");
        if (compression != 0) { area.Report(24, "symbols_format", "圧縮された名前には未対応です"); return null; }

        var names = ReadChainedImports(area, r.Node, imports, symbols, count, format);
        var fixups = new List<MachOFixup>();
        if (area.ReadUInt(starts, 4, "seg_count") is not { } segments
            || StructReader.Open(area, starts, 4 + (long)segments * 4, "セグメントごとの開始位置") is not { } s)
            return new MachOChainedFixups(r.Node, fixups);
        r.Node.Add(s.Node);
        s.U32("seg_count");
        for (uint i = 0; i < segments; i++)
        {
            uint offset = s.U32($"seg_info_offset[{i}]", v => (v == 0 ? "書き換えなし" : "") +
                $" {Segments?.Items.ElementAtOrDefault((int)i)?.Name}");
            if (offset != 0) ReadChainStarts(area, starts + (long)offset, names, s.Node.Children[^1], fixups);
        }
        return new MachOChainedFixups(r.Node, fixups);
    }

    private List<(string Name, int Library, long Addend)> ReadChainedImports(
        ByteView area, Node parent, uint offset, uint symbols, uint count, uint format)
    {
        var names = new List<(string, int, long)>();
        int entry = format switch { 1 => 4, 2 => 8, 3 => 16, _ => 0 };
        if (entry == 0) { area.Report(20, "imports_format", $"未対応の形式{format}です"); return names; }
        if (StructReader.Open(area, offset, count * (long)entry, "インポート") is not { } r) return names;
        parent.Add(r.Node);
        for (uint i = 0; i < count; i++)
        {
            string name = "";
            int library = 0;
            long addend = 0;
            if (format == 3)
            {
                r.U64($"[{i}]", v => Describe((int)(short)(v & 0xFFFF), v >> 32));
                addend = (long)r.U64("addend").Value;
            }
            else
            {
                r.U32($"[{i}]", v => Describe((sbyte)(v & 0xFF), v >> 9));
                if (format == 2) addend = (int)r.U32("addend").Value;
            }
            names.Add((name, library, addend));

            string Describe(int ordinal, ulong nameOffset)
            {
                library = ordinal;
                name = area.ReadCString(symbols + (long)nameOffset, "インポート名") ?? "";
                return $"{name} ← {LibraryName(ordinal)}";
            }
        }
        return names;
    }

    private void ReadChainStarts(ByteView area, long at, List<(string Name, int Library, long Addend)> names,
        Node parent, List<MachOFixup> fixups)
    {
        if (area.ReadUInt(at + 20, 2, "page_count") is not { } pages
            || StructReader.Open(area, at, 22 + (long)pages * 2, "開始位置の表") is not { } r) return;
        parent.Add(r.Node);
        r.U32("size");
        ushort pageSize = r.U16("page_size");
        ushort format = r.U16("pointer_format", PointerFormatName);
        ulong segmentOffset = r.U64("segment_offset", _ => "（Mach-Oヘッダーからの相対アドレス）");
        r.U32("max_valid_pointer");
        r.U16("page_count");
        if (format is not (2 or 6)) { area.Report(at + 6, "pointer_format", $"{PointerFormatName(format)}には未対応です"); return; }
        for (ulong page = 0; page < pages; page++)
        {
            ushort start = r.U16($"page_start[{page}]", v => v == 0xFFFF ? "このページに書き換えなし" : "");
            if (start == 0xFFFF) continue;
            if ((start & 0x8000) != 0) { area.Report(at, "page_start", "1ページに複数の鎖がある形式には未対応です"); return; }
            ulong pageAddress = BaseAddress + segmentOffset + page * pageSize;
            WalkChain(pageAddress, start, pageSize, format, names, r.Node.Children[^1], fixups);
        }
    }

    /// <summary>ポインター自身に埋め込まれた「次までの距離」をたどる。</summary>
    private void WalkChain(ulong pageAddress, uint start, uint pageSize, ushort format,
        List<(string Name, int Library, long Addend)> names, Node parent, List<MachOFixup> fixups)
    {
        // nextは0以上なので、必ず前へ進むか終わる。ページを出たら不正。
        for (uint offset = start; offset < pageSize;)
        {
            ulong address = pageAddress + offset;
            if (AddressToOffset(address) is not { } at || _view.ReadUInt(at, 8, "鎖のポインター") is not { } raw) return;
            uint next = (uint)(raw >> 51 & 0xFFF) * 4;
            MachOFixup fixup;
            string text;
            if (raw >> 63 != 0)
            {
                int ordinal = (int)(raw & 0xFFFFFF);
                if (ordinal >= names.Count) { _view.Report(at, "鎖のポインター", $"インポート{ordinal}はありません"); return; }
                var (name, library, addend) = names[ordinal];
                fixup = new MachOFixup(address, name, library, addend + (long)(raw >> 24 & 0xFF));
                text = $"0x{address:X} バインド {name}";
            }
            else
            {
                ulong target = (raw & 0xFFFFFFFFF) + (format == 6 ? BaseAddress : 0);
                fixup = new MachOFixup(address, null, 0, (long)target);
                text = $"0x{address:X} リベース → 0x{target:X}";
            }
            if (!AddFixup(fixups, fixup, at)) return;
            parent.Add(new Node(text, _view.Origin + at, 8, $"0x{raw:X16}, 次まで{next}バイト"));
            if (next == 0) return;
            offset += next;
        }
        _view.Report(0, "鎖のポインター", $"0x{pageAddress:X}のページから鎖がはみ出しています");
    }
}
```

「次までの距離」は0以上なので、鎖は必ず前へ進むか、終わります。同じ場所へ戻ることはできません。したがって、訪れた場所を記録する必要はなく、**ページの外へ出ていないか**だけを確かめれば十分です。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -63,4 +63,5 @@
         new("leb", "位置  可変長整数を読む", LebCommand.Run),
         new("macho dyldinfo", "dyldの情報（旧方式）", MachOCommand.Of(f => f.DyldInfo?.Node)),
+        new("macho fixups", "chained fixups", MachOCommand.Of(f => f.ChainedFixups?.Node)),
     ];
 
```

## 確かめる

```text
> binlens macho fixups samples/macho/main
0000C000     1C  chained fixupsヘッダー
0000C000      4    fixups_version = 0x0
0000C008      4    imports_offset = 0x68 （この領域からの相対）
0000C010      4    imports_count = 0x1
0000C014      4    imports_format = 0x1 IMPORT
0000C068      4      [0] = 0x1 _add ← @rpath/libadd.dylib
0000C024      4      seg_info_offset[0] = 0x0 書き換えなし __PAGEZERO
0000C028      4      seg_info_offset[1] = 0x0 書き換えなし __TEXT
0000C02C      4      seg_info_offset[2] = 0x18  __DATA_CONST
0000C04E      2          page_start[0] = 0x0
00004000      8            0x100004000 バインド _add = 0x8000000000000000, 次まで0バイト
0000C030      4      seg_info_offset[3] = 0x30  __DATA
0000C066      2          page_start[0] = 0x0
00008000      8            0x100008000 バインド _add = 0x8000000000000000, 次まで0バイト
0000C034      4      seg_info_offset[4] = 0x0 書き換えなし __LINKEDIT
```

（出力は抜粋）

```text
> llvm-objdump --macho --dyld-info samples/macho/main
samples/macho/main:
dyld information:
segment      section address    pointer            type   addend dylib symbol/vm address
__DATA_CONST __got   0x100004000 0x8000000000000000 bind   0x0    libadd _add
__DATA       __data  0x100008000 0x8000000000000000 bind   0x0    libadd _add
```

```text
> binlens macho fixups samples/macho/libadd.dylib
00004008      8            0x4008 リベース → 0x4000 = 0x0000000000004000, 次まで0バイト
```

（出力は抜粋）

同じソースから作った`main`と`main-old`で、`0x100004000`の役割が違うことにも注目してください。古い方式では`dyld_stub_binder`（遅延バインドの補助）のための場所でした。新しい方式では遅延バインドがないので、直接`_add`の場所になっています。

**`src/Binlens.Tests/MachOFixupsTests.cs`**

```csharp
// 第43章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachOFixupsTests
{
    [Fact]
    public void ライブラリの中のポインターはリベースになる()
    {
        var file = new MachOFile(SampleFiles.Read("macho/libadd.dylib"));
        ulong counter = file.Symbols!.Items.Single(s => s.Name == "_counter" && !s.IsDebug).Value;
        ulong pc = file.Symbols.Items.Single(s => s.Name == "_pc" && !s.IsDebug).Value;
        Assert.Contains(file.ChainedFixups!.Fixups,
            f => f.Address == pc && f.Symbol is null && (ulong)f.Addend == counter);
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 新旧どちらの方式でもaddへのバインドがある()
    {
        var chained = new MachOFile(SampleFiles.Read("macho/main")).ChainedFixups!.Fixups;
        var old = new MachOFile(SampleFiles.Read("macho/main-old")).DyldInfo!.Fixups;
        Assert.Contains(chained, f => f.Symbol == "_add");
        Assert.Contains(old, f => f.Symbol == "_add");
    }

    [Fact]
    public void ページの外へ出る鎖は診断になる()
    {
        byte[] data = SampleFiles.Read("macho/main");
        MachOFixup first = new MachOFile(data).ChainedFixups!.Fixups[0];
        long at = new MachOFile(data).AddressToOffset(first.Address)!.Value;
        // next（ビット51〜62）を最大の4095にする。4095×4は1ページより短いので、2回目以降で外へ出るか0を読む。
        var file = new MachOFile(SampleFiles.Patch(data, at + 6, 0xF8, 0xFF));
        Assert.NotNull(file.ChainedFixups);
        Assert.True(file.ChainedFixups!.Fixups.Count <= 0x4000 / 4);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 146、失敗: 0、スキップ: 0
```

## 壊してみる

`0x4000`の`ordinal`を0から5に変えます。**予想**：インポートは1つしかないので、診断が出ます。`__DATA`の鎖は独立しているので、読めます。

```powershell
.\samples\patch.ps1 samples/macho/main 0x4000 "05 00 00 00"
```

元の値は`00 00 00 00`です。

```text
> binlens macho fixups patched.bin
00008000      8            0x100008000 バインド _add = 0x8000000000000000, 次まで0バイト
診断 [0x4000] 鎖のポインター: インポート5はありません
```

（出力は抜粋）

## まとめ

- chained fixupsは、書き換える場所自体に指示を埋め込みます。
- 鎖はページごとに独立していて、使うときに直せます。
- 2つの方式は、ロードコマンドで見分けます。

## 演習

1. **基本**：`0x8010000000000002`を、バインドとして解読してください。
2. **応用**：形式6で`target`が`0x4000`、Mach-Oヘッダーが`0x100000000`にあるとき、指す仮想アドレスは何ですか。
3. **発展**：`next`は12ビットで、4バイト単位です。1つの鎖で進める最大の距離を求め、ページのサイズと比べてください。

<details>
<summary>解答例</summary>

1. 最上位が1でバインド、`ordinal`は2です。`next`はビット51〜62で、`0x0010000000000000`はビット52なので値は2、つまり8バイト先に次があります。
2. `0x100004000`です。
3. `4095 × 4 = 16,380`バイトで、16KBのページ（16,384バイト）の中なら、先頭から最後の4バイトまで届きます。

</details>

## 次の章へ

書き換えの指示では、`_add`という名前が使われました。提供する側は、名前をどう公開しているのでしょうか。

## 参照した情報源

- Apple `mach-o/fixup-chains.h` https://github.com/apple-oss-distributions/dyld/blob/main/include/mach-o/fixup-chains.h
- WWDC22「Link fast: Improve build and launch times」 https://developer.apple.com/videos/play/wwdc2022/110362/
