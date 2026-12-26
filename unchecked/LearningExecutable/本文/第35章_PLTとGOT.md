# 第35章 PLTとGOT

## この章の問い

共有ライブラリの関数は、最初の呼び出しで何が起きるのでしょうか。

伝統的な答えは、「**最初に呼ばれたときに探し、見つけたアドレスを覚える**」です。これを**遅延束縛**と呼びます。ただし現在の多くの環境では、安全のために**起動時にすべて探します**。両方を見比べます。

## 手で読む

`main`の中で`add`を呼ぶと、まず`0x1070`へ飛びます。

`samples/elf/main`の0x1070から

```text
00001070  F3 0F 1E FA FF 25 56 2F  00 00 66 0F 1F 44 00 00  .....%V/..f..D..
```

- `F3 0F 1E FA`は`endbr64`、間接的なジャンプの行き先として認める印です。
- `FF 25 56 2F 00 00`は、「今の場所から`0x2F56`先にある値を読み、そこへ飛べ」という命令です。

基準は次の命令の先頭`0x107A`なので、`0x107A + 0x2F56 = 0x3FD0`です。第34章で、`add`の`JUMP_SLOT`があった場所です。

ファイル上で`0x3FD0`に入っている値を見ます。仮想アドレス`0x3FD0`は、ファイルの`0x2FD0`です。

`samples/elf/main`の0x2FD0から

```text
00002FD0  40 10 00 00 00 00 00 00                           @.......
```

`0x1040`です。`add`のアドレスではありません。何を指しているのでしょうか。

`samples/elf/main`の0x1040から

```text
00001040  F3 0F 1E FA 68 01 00 00  00 E9 D2 FF FF FF 66 90  ....h.........f.
```

`68 01 00 00 00`は「1を積む」、`E9 …`は「先頭の`0x1020`へ飛ぶ」です。1は、`DT_JMPREL`の添字です。ここから、動的ローダーの検索処理が始まります。

## 仕様を読む

### 2つの部品

- **GOT**（global offset table）：アドレスを入れる枠の並び。PEのIATに当たります。
- **PLT**（procedure linkage table）：枠を読んで飛ぶ、短いコードの並び。

### 遅延束縛の流れ

```text
1回目  call add@plt → 枠（初期値0x1040）→ 1を積む → 動的ローダーが検索
                        ↑                                    │
                        └──────── addの本当のアドレス ←──────┘

2回目  call add@plt → 枠（addのアドレス）→ add
```

使わない関数を探さずに済むので、起動が速くなります。

### 起動時の束縛とRELRO

弱点は、GOTが**実行中ずっと書き込める**ことです。攻撃者が枠を書き換えれば、好きな場所を呼び出させることができます。

そこで、起動時にすべての枠を埋め、その後GOTを読み取り専用にします。次の2つの組み合わせです。

| 仕組み | 表す場所 |
|---|---|
| 起動時に全部探す（`BIND_NOW`） | `DT_FLAGS`の8、`DT_FLAGS_1`の1、または`DT_BIND_NOW` |
| 再配置後に読み取り専用にする | `PT_GNU_RELRO` |

両方がそろった状態を、一般に**Full RELRO**と呼びます。`main`はこちらです。遅延束縛の`main-lazy`では、GOTの後半がRELROの範囲の外にあります。

### .plt.sec

x64の新しいコンパイラーでは、PLTが2つに分かれます。`.plt.sec`が呼び出しの入口、`.plt`が検索への入口です。`endbr64`を入れると1つの枠に収まらないため、分けられました。

## 実装する

**`src/Binlens.Core/Elf/ElfFile.Plt.cs`**

```csharp
// 第35章 PLTとGOT
namespace Binlens.Core.Elf;

public sealed partial class ElfFile
{
    public Node? Plt => field ??= ReadPlt();

    private Node? ReadPlt()
    {
        if (Dynamic is not { } d || Relocations is null) return null;
        bool is64 = Header!.Is64;
        int word = is64 ? 8 : 4;
        var root = new Node("PLTとGOT", 0, 0);
        bool now = d[DtBindNow] is not null || ((d[DtFlags] ?? 0) & 8) != 0 || ((d[DtFlags1] ?? 0) & 1) != 0;
        root.Add("束縛の時期", now ? "起動時にすべて（BIND_NOW）" : "最初の呼び出し時（遅延束縛）");
        ElfSegment? relro = Segments!.Items.FirstOrDefault(s => s.Type == PtGnuRelro);
        root.Add("RELRO", relro is null ? "なし"
            : $"0x{relro.Address:X}+0x{relro.MemorySize:X}を、再配置後に読み取り専用にする");

        Dictionary<ulong, ulong> stubs = FindStubs();
        foreach (ElfRelocation item in Relocations.Items)
        {
            bool viaPlt = item.Table == "DT_JMPREL";
            if (!viaPlt && !stubs.ContainsKey(item.Address)) continue;
            Node slot = AddressToOffset(item.Address) is { } at
                && _view.ReadUInt(at, word, "GOTの枠") is { } initial
                ? new Node($"GOT 0x{item.Address:X}", at, word,
                    $"{item.Name}, ファイル上の初期値 0x{initial:X}{DescribeAddress(initial)}")
                : new Node($"GOT 0x{item.Address:X}", 0, 0, item.Name);
            if (stubs.TryGetValue(item.Address, out ulong stub))
                slot.Add("呼び出しの入口", $"0x{stub:X}{DescribeAddress(stub)}");
            if (relro is not null && item.Address >= relro.Address && item.Address - relro.Address < relro.MemorySize)
                slot.Add("保護", "RELROの範囲内");
            root.Add(slot);
        }
        return root;
    }

    private string DescribeAddress(ulong address) =>
        Sections?.Items.FirstOrDefault(s => (s.Flags & 2) != 0 && address >= s.Address && address - s.Address < s.Size)
            is { } section ? $"（{section.Name}）" : "";

    /// <summary>
    /// x64のPLTは「jmp [rip+変位]」（FF 25 変位）でGOTの枠を読む。
    /// これを探して「枠のアドレス → スタブのアドレス」の対応を作る。
    /// </summary>
    private Dictionary<ulong, ulong> FindStubs()
    {
        var stubs = new Dictionary<ulong, ulong>();
        if (Header!.Machine != MachineX64) return stubs;
        foreach (ElfSection s in Sections?.Items ?? [])
        {
            if (!s.Name.StartsWith(".plt", StringComparison.Ordinal)
                || !_view.TryGet(ByteView.ToOffset(s.Offset), ByteView.ToOffset(s.Size), s.Name, out var code)) continue;
            int entry = s.EntrySize is 8 or 16 ? (int)s.EntrySize : 16;
            for (int start = 0; start + entry <= code.Length; start += entry)
            {
                int jump = code.Slice(start, entry).IndexOf((ReadOnlySpan<byte>)[0xFF, 0x25]);
                if (jump < 0 || jump + 6 > entry) continue;
                int displacement = (int)Integers.Read(code.Slice(start + jump + 2, 4), Endian.Little);
                ulong next = s.Address + (ulong)(start + jump + 6);
                stubs.TryAdd(next + (ulong)displacement, s.Address + (ulong)start);
            }
        }
        return stubs;
    }
}
```

`FindStubs`は、x64の`FF 25`という命令を探して、入口と枠を結びつけます。機械語の一部を読むので、CPUごとに別の処理が必要です。本書ではx64だけに対応し、ほかのCPUでは枠の情報だけを表示します。

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -54,4 +54,5 @@
         new("elf versions", "シンボルのバージョン", ElfCommand.Of(f => f.Versions?.Node)),
         new("elf relocs", "再配置", ElfCommand.Of(f => f.Relocations?.Node)),
+        new("elf plt", "PLTとGOT", ElfCommand.Of(f => f.Plt)),
     ];
 
```

## 確かめる

```text
> binlens elf plt samples/elf/main
                 PLTとGOT
                   束縛の時期 = 起動時にすべて（BIND_NOW）
                   RELRO = 0x3DA0+0x260を、再配置後に読み取り専用にする
00002FF8      8    GOT 0x3FF8 = __cxa_finalize@GLIBC_2.2.5, ファイル上の初期値 0x0
                     呼び出しの入口 = 0x1050（.plt.got）
                     保護 = RELROの範囲内
00002FC8      8    GOT 0x3FC8 = printf@GLIBC_2.2.5, ファイル上の初期値 0x1030（.plt）
                     呼び出しの入口 = 0x1060（.plt.sec）
                     保護 = RELROの範囲内
00002FD0      8    GOT 0x3FD0 = add@LIBADD_1.0, ファイル上の初期値 0x1040（.plt）
                     呼び出しの入口 = 0x1070（.plt.sec）
                     保護 = RELROの範囲内
```

```text
> binlens elf plt samples/elf/main-lazy
                 PLTとGOT
                   束縛の時期 = 最初の呼び出し時（遅延束縛）
                   RELRO = 0x403DE8+0x218を、再配置後に読み取り専用にする
00003000      8    GOT 0x404000 = printf@GLIBC_2.2.5, ファイル上の初期値 0x401030（.plt）
                     呼び出しの入口 = 0x401050（.plt.sec）
00003008      8    GOT 0x404008 = add@LIBADD_1.0, ファイル上の初期値 0x401040（.plt）
                     呼び出しの入口 = 0x401060（.plt.sec）
```

`main-lazy`の枠には「RELROの範囲内」がありません。実行中も書き込めます。

```text
> wsl objdump -d -j .plt.sec samples/elf/main
0000000000001070 <add@plt>:
    1070:	f3 0f 1e fa          	endbr64
    1074:	ff 25 56 2f 00 00    	jmp    *0x2f56(%rip)        # 3fd0 <add@LIBADD_1.0>
    107a:	66 0f 1f 44 00 00    	nopw   0x0(%rax,%rax,1)
```

（出力は抜粋）

**`src/Binlens.Tests/ElfPltTests.cs`**

```csharp
// 第35章
using Binlens.Core;
using Binlens.Core.Elf;

namespace Binlens.Tests;

public class ElfPltTests
{
    [Theory]
    [InlineData("elf/main", "起動時")]
    [InlineData("elf/main-lazy", "遅延束縛")]
    public void 束縛の時期とスタブ(string path, string expected)
    {
        Node plt = new ElfFile(SampleFiles.Read(path)).Plt!;
        Assert.Contains(expected, plt.Children[0].Value);
        Node slot = plt.Children.Single(n => n.Value.StartsWith("add"));
        Assert.Contains(slot.Children, n => n.Name == "呼び出しの入口");
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 116、失敗: 0、スキップ: 0
```

## 壊してみる

`main`の`DT_FLAGS`から、`BIND_NOW`の8を消します。**予想**：遅延束縛に変わるように思えますが、同じ指示が`DT_FLAGS_1`にもあるので、変わりません。

```powershell
.\samples\patch.ps1 samples/elf/main 0x2F08 "00"
```

元の値は`08`です。

```text
> binlens elf plt patched.bin
                   束縛の時期 = 起動時にすべて（BIND_NOW）
                   RELRO = 0x3DA0+0x260を、再配置後に読み取り専用にする
```

（出力は抜粋）

1つの性質が複数の場所に書かれているとき、1か所だけを見て判断すると間違えます。

## まとめ

- PLTはコード、GOTは枠です。
- 遅延束縛では、最初の呼び出しで枠が書き換わります。
- Full RELROでは、起動時にすべて埋めてから、書き込みを禁止します。

## 演習

1. **基本**：`0x1060`の入口が使う枠のアドレスを、バイト列`FF 25 5E 2F 00 00`から計算してください。
2. **応用**：`main`は起動時に束縛するのに、枠の初期値が`.plt`を指しているのはなぜだと思いますか。
3. **発展**：PEには、遅延束縛に当たる仕組みがありますか。

<details>
<summary>解答例</summary>

1. 次の命令は`0x106A`なので、`0x106A + 0x2F5E = 0x3FC8`です。
2. リンカーは、どちらの方式でも同じ形で初期値を書くからだと考えられます。起動時に必ず上書きされるので、害はありません。
3. 通常のインポートは起動時の束縛です。第14章の演習で触れた遅延インポートが、遅延束縛に近い仕組みです。

</details>

## 次の章へ

この部の最後に、ずっと後回しにしてきた疑問に答えます。`main`はなぜ`ET_DYN`なのでしょうか。

## 参照した情報源

- x86-64 psABI「Procedure Linkage Table」 https://gitlab.com/x86-psABIs/x86-64-ABI
- `ld.so(8)`（`LD_BIND_NOW`） https://man7.org/linux/man-pages/man8/ld.so.8.html
- `ld(1)`（`-z now`、`-z relro`） https://man7.org/linux/man-pages/man1/ld.1.html
