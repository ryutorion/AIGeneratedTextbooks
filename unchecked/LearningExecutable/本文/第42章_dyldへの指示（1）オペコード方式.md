# 第42章 dyldへの指示（1）オペコード方式

## この章の問い

dyldは、どのアドレスに、何を書き込むのでしょうか。

書き込む場所の一覧は、表ではなく、**小さなプログラム**として書かれています。1バイトの命令（オペコード）を順に実行すると、「ここに、このシンボルのアドレスを書く」という指示が得られます。

書き換えの記録方式は、Mach-Oに**2種類**あります。この章では、長く使われてきたオペコード方式を扱います。新しい方式は次の章です。

## 手で読む

`main-old`は、古い方式で作ったファイルです。`LC_DYLD_INFO_ONLY`によると、バインドの命令は`0xC008`から40バイトです。後半の`0xC01F`から読みます。

`samples/macho/main-old`の0xC01Fから

```text
0000C01F  40 5F 61 64 64 00 51 11  73 08 90 00              @_add.Q.s...
```

各バイトを、上位4ビット（命令）と下位4ビット（小さな値）に分けます。

| バイト列 | 命令 | 意味 |
|---|---|---|
| `40 5F 61 64 64 00` | 4：シンボル名 | `_add` |
| `51` | 5：種類 | 1（ポインター） |
| `11` | 1：ライブラリ | 1番 |
| `73 08` | 7：場所 | セグメント3の、先頭から8 |
| `90` | 9：実行 | ここに書く |
| `00` | 0：終わり | |

セグメントは0から数えます。3番は`__DATA`で、アドレスは`0x100008000`です。したがって「`0x100008008`に、`libadd.dylib`の`_add`のアドレスを書け」という指示です。

## 仕様を読む

### 用語

- **リベース**（rebase）：自分の中を指すポインターを、置き場所に合わせて直すこと。PEのベース再配置に当たります。
- **バインド**（bind）：ほかのライブラリのシンボルのアドレスを書くこと。PEのインポートに当たります。

### 4つの命令列

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x08 | 4 | `rebase_off` | リベースの命令列の位置 |
| 0x0C | 4 | `rebase_size` | そのサイズ |
| 0x10 | 4 | `bind_off` | 起動時のバインド |
| 0x14 | 4 | `bind_size` | そのサイズ |
| 0x18 | 4 | `weak_bind_off` | 弱いシンボルのバインド（C++など） |
| 0x1C | 4 | `weak_bind_size` | そのサイズ |
| 0x20 | 4 | `lazy_bind_off` | 最初に呼ばれたときのバインド |
| 0x24 | 4 | `lazy_bind_size` | そのサイズ |
| 0x28 | 4 | `export_off` | エクスポート（第44章） |
| 0x2C | 4 | `export_size` | そのサイズ |

### バインドの命令

| 上位4ビット | 名前 | 動作 |
|---|---|---|
| `0x00` | `DONE` | 終わり |
| `0x10` | `SET_DYLIB_ORDINAL_IMM` | ライブラリの番号を設定 |
| `0x40` | `SET_SYMBOL_TRAILING_FLAGS_IMM` | シンボル名を設定 |
| `0x50` | `SET_TYPE_IMM` | 種類を設定 |
| `0x60` | `SET_ADDEND_SLEB` | 加算値を設定 |
| `0x70` | `SET_SEGMENT_AND_OFFSET_ULEB` | 場所を設定 |
| `0x80` | `ADD_ADDR_ULEB` | 場所を進める |
| `0x90` | `DO_BIND` | 今の設定で書き、場所を8進める |

状態（番号、名前、場所）を覚えておき、変わったものだけを設定し直します。同じ値の繰り返しを省けるので、表より小さくなります。

リベースの命令も似ていますが、番号と意味の対応が違います。たとえば`0x50`は、バインドでは種類の設定、リベースでは「指定した回数だけ直す」です。

### 遅延バインドの癖

遅延バインドの命令列では、`DONE`は終わりではなく**1件ごとの区切り**です。最初に呼ばれたときに、必要な1件だけを途中から実行するからです。`DONE`で止まる実装では、2件目以降を見落とします。

## 実装する

**`src/Binlens.Core/MachO/MachOFile.DyldInfo.cs`**

```csharp
// 第42章 dyldの情報（旧方式：オペコード）
namespace Binlens.Core.MachO;

/// <summary>Symbol が null ならリベース（自分の中へのポインター）、そうでなければバインド。</summary>
public sealed record MachOFixup(ulong Address, string? Symbol, int Library, long Addend);
public sealed record MachODyldInfo(Node Node, IReadOnlyList<MachOFixup> Fixups, long ExportOffset, long ExportSize);

public sealed partial class MachOFile
{
    private const int MaxFixups = 1_000_000;

    public MachODyldInfo? DyldInfo => field ??= ReadDyldInfo();

    private MachODyldInfo? ReadDyldInfo()
    {
        if (CommandsOf(LcDyldInfo, LcDyldInfoOnly).FirstOrDefault() is not { } command
            || OpenCommand(command, 48) is not { } r) return null;
        var areas = new List<(string Title, uint Offset, uint Size)>();
        foreach (string name in (string[])["rebase", "bind", "weak_bind", "lazy_bind", "export"])
        {
            uint offset = r.U32(name + "_off", v => v == 0 ? "（なし）" : "（ファイルオフセット）");
            uint size = r.U32(name + "_size");
            areas.Add((name, offset, size));
        }
        var fixups = new List<MachOFixup>();
        foreach (var (title, offset, size) in areas.Take(4))
        {
            if (size == 0 || !_view.TryGet(offset, size, title, out _)) continue;
            Node node = r.Node.Add(new Node(title, _view.Origin + offset, size));
            if (title == "rebase") RunRebase(node, offset, (long)offset + size, fixups);
            else RunBind(node, offset, (long)offset + size, title == "lazy_bind", fixups);
        }
        return new MachODyldInfo(r.Node, fixups, areas[4].Offset, areas[4].Size);
    }

    private ulong SegmentAddress(int index, long at)
    {
        if (Segments?.Items.ElementAtOrDefault(index) is { } s) return s.Address;
        _view.Report(at, "dyldの情報", $"セグメント{index}はありません");
        return 0;
    }

    /// <summary>書き換え先がどのセグメントにも入らなければ、診断を残して false。</summary>
    private bool AddFixup(List<MachOFixup> fixups, MachOFixup fixup, long at)
    {
        bool inside = Segments?.Items.Any(s =>
            fixup.Address >= s.Address && fixup.Address - s.Address < s.MemorySize) ?? false;
        if (!inside) { _view.Report(at, "dyldの情報", $"0x{fixup.Address:X}はどのセグメントにもありません"); return false; }
        if (fixups.Count >= MaxFixups) { _view.Report(at, "dyldの情報", "書き換えの個数が多すぎます"); return false; }
        fixups.Add(fixup);
        return true;
    }

    private void RunRebase(Node node, long start, long end, List<MachOFixup> fixups)
    {
        ulong address = 0;
        for (long at = start; at < end;)
        {
            long from = at;
            if (_view.ReadUInt(at++, 1, "リベースのオペコード") is not { } b) return;
            int immediate = (int)(b & 0x0F);
            bool ok = true;
            ulong Uleb() { ulong? v = Leb128.ReadUnsigned(_view, ref at, end, "リベースの値"); ok &= v is not null; return v ?? 0; }
            void Repeat(ulong times, ulong step)
            {
                for (ulong i = 0; ok && i < times; i++, address += step)
                    ok = AddFixup(fixups, new MachOFixup(address, null, 0, 0), from);
            }
            string text;
            switch (b & 0xF0)
            {
                case 0x00: node.Add(new Node("DONE", _view.Origin + from, 1)); return;
                case 0x10: text = $"SET_TYPE {immediate}"; break;
                case 0x20: address = SegmentAddress(immediate, from) + Uleb(); text = $"SET_SEGMENT_AND_OFFSET → 0x{address:X}"; break;
                case 0x30: address += Uleb(); text = $"ADD_ADDR → 0x{address:X}"; break;
                case 0x40: address += (ulong)immediate * 8; text = $"ADD_ADDR_IMM_SCALED → 0x{address:X}"; break;
                case 0x50: text = $"DO_REBASE {immediate}回（0x{address:X}から）"; Repeat((ulong)immediate, 8); break;
                case 0x60: { ulong n = Uleb(); text = $"DO_REBASE {n}回（0x{address:X}から）"; Repeat(n, 8); break; }
                case 0x70: { text = $"DO_REBASE 1回（0x{address:X}）して進む"; ulong skip = Uleb(); Repeat(1, 8 + skip); break; }
                case 0x80: { ulong n = Uleb(), skip = Uleb(); text = $"DO_REBASE {n}回、{skip}バイトおき"; Repeat(n, 8 + skip); break; }
                default: _view.Report(from, "リベース", $"未知のオペコード0x{b:X2}"); return;
            }
            node.Add(new Node(text, _view.Origin + from, at - from));
            if (!ok) return;
        }
    }

    private void RunBind(Node node, long start, long end, bool lazy, List<MachOFixup> fixups)
    {
        ulong address = 0;
        string symbol = "";
        int library = 0;
        long addend = 0;
        for (long at = start; at < end;)
        {
            long from = at;
            if (_view.ReadUInt(at++, 1, "バインドのオペコード") is not { } b) return;
            int immediate = (int)(b & 0x0F);
            bool ok = true;
            ulong Uleb() { ulong? v = Leb128.ReadUnsigned(_view, ref at, end, "バインドの値"); ok &= v is not null; return v ?? 0; }
            void Bind(ulong step)
            {
                ok = ok && AddFixup(fixups, new MachOFixup(address, symbol, library, addend), from);
                address += step;
            }
            string text;
            switch (b & 0xF0)
            {
                case 0x00:
                    node.Add(new Node("DONE", _view.Origin + from, 1));
                    if (lazy) continue; // 遅延バインドでは、1件ごとの区切りとして現れる
                    return;
                case 0x10: library = immediate; text = $"SET_DYLIB_ORDINAL {LibraryName(library)}"; break;
                case 0x20: library = (int)Uleb(); text = $"SET_DYLIB_ORDINAL {LibraryName(library)}"; break;
                case 0x30: library = immediate == 0 ? 0 : immediate - 16; text = $"SET_DYLIB_SPECIAL {LibraryName(library)}"; break;
                case 0x40:
                    if (_view.ReadCString(at, "シンボル名") is not { } name) return;
                    symbol = name;
                    at += System.Text.Encoding.UTF8.GetByteCount(name) + 1;
                    text = $"SET_SYMBOL {name}";
                    break;
                case 0x50: text = $"SET_TYPE {immediate}"; break;
                case 0x60:
                    if (Leb128.ReadSigned(_view, ref at, end, "加算値") is not { } a) return;
                    addend = a;
                    text = $"SET_ADDEND {addend}";
                    break;
                case 0x70: address = SegmentAddress(immediate, from) + Uleb(); text = $"SET_SEGMENT_AND_OFFSET → 0x{address:X}"; break;
                case 0x80: address += Uleb(); text = $"ADD_ADDR → 0x{address:X}"; break;
                case 0x90: text = $"DO_BIND 0x{address:X} ← {symbol}"; Bind(8); break;
                case 0xA0: { text = $"DO_BIND 0x{address:X} ← {symbol} して進む"; ulong skip = Uleb(); Bind(8 + skip); break; }
                case 0xB0: text = $"DO_BIND 0x{address:X} ← {symbol} して進む"; Bind(8 + (ulong)immediate * 8); break;
                case 0xC0:
                {
                    ulong n = Uleb(), skip = Uleb();
                    text = $"DO_BIND {n}回、{skip}バイトおき ← {symbol}";
                    for (ulong i = 0; ok && i < n; i++) Bind(8 + skip);
                    break;
                }
                default: _view.Report(from, "バインド", $"未対応のオペコード0x{b:X2}"); return;
            }
            node.Add(new Node(text, _view.Origin + from, at - from));
            if (!ok) return;
        }
    }
}
```

実際に書き込むのではなく、「どこに何を書くか」を一覧にします。

命令列には、回数を指定する命令があります。数バイトで「10億回くり返せ」と書けるので、件数の上限（`MaxFixups`）と、場所がセグメントの中かどうかの検査が欠かせません。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -62,4 +62,5 @@
         new("macho dylibs", "依存ライブラリ", MachOCommand.Of(f => f.Dylibs.Node)),
         new("leb", "位置  可変長整数を読む", LebCommand.Run),
+        new("macho dyldinfo", "dyldの情報（旧方式）", MachOCommand.Of(f => f.DyldInfo?.Node)),
     ];
 
```

## 確かめる

```text
> binlens macho dyldinfo samples/macho/main-old
0000C000      8    rebase
0000C000      1      SET_TYPE 1
0000C001      2      SET_SEGMENT_AND_OFFSET → 0x100008000
0000C003      1      DO_REBASE 1回（0x100008000から）
0000C004      1      DONE
0000C008     28    bind
0000C008     12      SET_SYMBOL dyld_stub_binder
0000C01A      1      SET_TYPE 1
0000C01B      1      SET_DYLIB_ORDINAL /usr/lib/libSystem.B.dylib
0000C01C      2      SET_SEGMENT_AND_OFFSET → 0x100004000
0000C01E      1      DO_BIND 0x100004000 ← dyld_stub_binder
0000C01F      6      SET_SYMBOL _add
0000C025      1      SET_TYPE 1
0000C026      1      SET_DYLIB_ORDINAL @rpath/libadd.dylib
0000C027      2      SET_SEGMENT_AND_OFFSET → 0x100008008
0000C029      1      DO_BIND 0x100008008 ← _add
0000C02A      1      DONE
0000C030     10    lazy_bind
0000C030      2      SET_SEGMENT_AND_OFFSET → 0x100008000
0000C032      1      SET_DYLIB_ORDINAL @rpath/libadd.dylib
0000C033      6      SET_SYMBOL _add
0000C039      1      DO_BIND 0x100008000 ← _add
```

（出力は抜粋）

```text
> llvm-objdump --macho --rebase --bind --lazy-bind samples/macho/main-old
samples/macho/main-old:

Rebase table:
segment  section            address     type
__DATA   __la_symbol_ptr    0x100008000  pointer

Bind table:
segment  section            address    type       addend dylib            symbol
__DATA_CONST __got              0x100004000 pointer         0 libSystem        dyld_stub_binder
__DATA   __data             0x100008008 pointer         0 libadd           _add

Lazy bind table:
segment  section            address     dylib            symbol
__DATA   __la_symbol_ptr    0x100008000 libadd           _add
```

4件すべてが一致しました。

**`src/Binlens.Tests/MachODyldInfoTests.cs`**

```csharp
// 第42章
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class MachODyldInfoTests
{
    private static readonly byte[] Main = SampleFiles.Read("macho/main-old");

    [Fact]
    public void addへのバインドは通常と遅延の2か所()
    {
        var file = new MachOFile(Main);
        Assert.Equal(2, file.DyldInfo!.Fixups.Count(f => f.Symbol == "_add"));
        Assert.Contains(file.DyldInfo.Fixups, f => f.Symbol is null); // リベース
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void 回数が巨大でもセグメントの外で止まる()
    {
        long at = new MachOFile(Main).DyldInfo!.Node.Children.Single(n => n.Name == "rebase").Offset;
        // SET_SEGMENT 3（__DATA）+0、DO_REBASE_ULEB_TIMES 約340億回
        var file = new MachOFile(SampleFiles.Patch(Main, at, 0x23, 0x00, 0x60, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F));
        Assert.NotNull(file.DyldInfo);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 143、失敗: 0、スキップ: 0
```

## 壊してみる

リベースのセグメント番号を3から15に変えます（`23`を`2F`に）。**予想**：セグメントは5つしかないので、診断が出ます。バインドには影響しません。

```powershell
.\samples\patch.ps1 samples/macho/main-old 0xC001 "2F"
```

元の値は`23`です。

```text
> binlens macho dyldinfo patched.bin
0000C000      8    rebase
0000C01E      1      DO_BIND 0x100004000 ← dyld_stub_binder
0000C029      1      DO_BIND 0x100008008 ← _add
0000C039      1      DO_BIND 0x100008000 ← _add
診断 [0xC001] dyldの情報: セグメント15はありません
```

（出力は抜粋）

## まとめ

- 書き換えの指示は、状態を持つ小さな命令列です。
- リベースは自分の中、バインドはほかのライブラリが相手です。
- 遅延バインドの`DONE`は、区切りであって終わりではありません。

## 演習

1. **基本**：`72 00`を解読してください。
2. **応用**：リベースの命令列`11 23 00 51 00`を、1つずつ説明してください。
3. **発展**：ELFの再配置の表では、1件に24バイト使いました。オペコード方式では、`_add`の遅延バインドに何バイト使っていますか。それぞれの長所を比べてください。

<details>
<summary>解答例</summary>

1. 場所を、セグメント2（`__DATA_CONST`）の先頭に設定します。
2. 種類をポインターにする。場所をセグメント3の先頭にする。1回直す。終わり。
3. `0xC030`から`DONE`まで11バイトです。オペコードは小さく、表はN番目の項目をすぐに読めます。

</details>

## 次の章へ

この方式は小さい代わりに、起動のたびに命令を実行する必要があります。より速い方法が、次の章のchained fixupsです。

## 参照した情報源

- Apple `mach-o/loader.h`（`dyld_info_command`、`BIND_OPCODE_…`、`REBASE_OPCODE_…`） https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/loader.h
- dyldのソースコード https://github.com/apple-oss-distributions/dyld
