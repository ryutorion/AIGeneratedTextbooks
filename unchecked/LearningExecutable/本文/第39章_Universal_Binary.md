# 第39章 Universal Binary

## この章の問い

複数のCPU向けのコードを、どう1つのファイルに束ねているのでしょうか。

**完全なMach-Oファイルを、そのまま複数並べ**、先頭に目録を付けただけです。これを**Universal Binary**（またはfat binary）と呼びます。

## 手で読む

`samples/macho/libadd-universal`の0から

```text
00000000  CA FE BA BE 00 00 00 01  01 00 00 0C 00 00 00 00  ................
00000010  00 00 40 00 00 00 83 50  00 00 00 0E 00 00 00 00  ..@....P........
```

`CA FE BA BE`で始まります。ここで重大な注意があります。この目録は**ビッグエンディアン**です。

| 位置 | バイト列 | 値 | 意味 |
|---|---|---|---|
| `0x00` | `CA FE BA BE` | `0xCAFEBABE` | 印 |
| `0x04` | `00 00 00 01` | 1 | 中身の個数 |
| `0x08` | `01 00 00 0C` | `0x0100000C` | arm64 |
| `0x10` | `00 00 40 00` | `0x4000` | 中身の位置 |
| `0x14` | `00 00 83 50` | `0x8350` | 中身のサイズ |
| `0x18` | `00 00 00 0E` | 14 | アラインメント（2の14乗） |

中身を見ます。

`samples/macho/libadd-universal`の0x4000から

```text
00004000  CF FA ED FE 0C 00 00 01  00 00 00 00 06 00 00 00  ................
```

`CF FA ED FE`、リトルエンディアンのMach-Oです。**外側はビッグ、内側はリトル**です。

> 本書のサンプルは、中身がarm64の1つだけです。複数の中身を持つファイルも、目録の項目が増えるだけで、読み方は同じです。

## 仕様を読む

### 目録

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `magic` | `0xCAFEBABE`、または`0xCAFEBABF` |
| 0x04 | 4 | `nfat_arch` | 中身の個数 |

続いて、1件20バイトの項目が並びます。

| オフセット | サイズ | 名前 | 意味 |
|---|---|---|---|
| 0x00 | 4 | `cputype` | CPU |
| 0x04 | 4 | `cpusubtype` | CPUの詳しい種類 |
| 0x08 | 4 | `offset` | 中身の位置（ファイルオフセット） |
| 0x0C | 4 | `size` | 中身のサイズ |
| 0x10 | 4 | `align` | アラインメント（2の何乗か） |

`0xCAFEBABF`のときは、`offset`と`size`が8バイトになり、最後に予約の4バイトが付いて、1件32バイトです。4GBを超えるファイルのための形式です。

カーネルは、動かしているCPUに合う中身を1つ選び、そこだけを読み込みます。

### 中の位置の基準

中身のMach-Oに書かれた「ファイルオフセット」は、**そのMach-Oの先頭からの距離**です。Universal Binaryの先頭からではありません。中身は、束ねる前と1バイトも変わらないからです。

### Javaのクラスファイル

`CA FE BA BE`は、Javaのクラスファイルの印でもあります。第7章では、続く値で見分けました。クラスファイルでは、ここに版の番号が入り、必ず45以上になります。

## 実装する

**`src/Binlens.Core/MachO/UniversalFile.cs`**

```csharp
// 第39章 Universal Binary
namespace Binlens.Core.MachO;

public sealed record UniversalSlice(uint CpuType, uint CpuSubtype, ByteView View);

public sealed class UniversalFile
{
    public Diagnostics Diagnostics { get; } = new();
    public Node? Node { get; }
    public IReadOnlyList<UniversalSlice> Slices { get; } = [];

    public UniversalFile(ReadOnlyMemory<byte> data)
    {
        // 中身のエンディアンに関係なく、外側のヘッダーは常にビッグエンディアン。
        var view = new ByteView(data, Endian.Big, Diagnostics);
        if (view.ReadUInt(0, 4, "magic") is not { } magic) return;
        if (magic is not (0xCAFEBABE or 0xCAFEBABF))
        {
            view.Report(0, "magic", "Universal Binaryではありません");
            return;
        }
        bool is64 = magic == 0xCAFEBABF;
        if (view.ReadUInt(4, 4, "nfat_arch") is not { } count) return;
        int entry = is64 ? 32 : 20;
        if (StructReader.Open(view, 0, 8 + ByteView.TableSize(count, entry), "Universalヘッダー") is not { } r) return;
        r.U32("magic", _ => is64 ? "FAT_MAGIC_64" : "FAT_MAGIC");
        r.U32("nfat_arch");
        Node = r.Node;
        var slices = new List<UniversalSlice>();
        for (ulong i = 0; i < count; i++)
        {
            uint cpu = r.U32($"[{i}] cputype", MachOFile.CpuName);
            uint subtype = r.U32("cpusubtype");
            ulong offset = r.Native("offset", is64, _ => "（ファイルオフセット）");
            ulong size = r.Native("size", is64);
            r.U32("align", v => $"（2の{v}乗）");
            if (is64) r.U32("reserved");
            long at = ByteView.ToOffset(offset), length = ByteView.ToOffset(size);
            if (at >= 0 && at < r.Node.Length) view.Report(at, $"[{i}]", "中身がヘッダーと重なっています");
            else if (view.Slice(at, length, $"[{i}]の中身") is { } slice)
                slices.Add(new UniversalSlice(cpu, subtype, slice));
        }
        Slices = slices;
    }
}
```

中身は、`Slice`で切り出した窓を通して読みます。窓の先頭が0になるので、中の「ファイルオフセット」がそのまま使えます。一方、画面に表示する位置は、窓が覚えている元の位置を足した値です。

**`src/Binlens.Cli/UniversalCommand.cs`**

```csharp
// 第39章 macho universalコマンド
using Binlens.Core.MachO;

namespace Binlens.Cli;

public static class UniversalCommand
{
    public static int Run(CommandArgs args, TextWriter output)
    {
        var file = new UniversalFile(args.ReadFile());
        foreach (UniversalSlice slice in file.Slices)
            if (new MachOFile(slice.View).Header is { } header) file.Node!.Add(header.Node);
        return NodePrinter.Write(file.Node, file.Diagnostics, args, output);
    }
}
```

**`src/Binlens.Cli/App.cs`**（変更点。`+`の行を足し、`-`の行を消す）

```diff
@@ -58,4 +58,5 @@
         new("macho commands", "ヘッダーとロードコマンド", MachOCommand.Of(f => f.Header?.Node)),
         new("macho segments", "セグメントとセクション", MachOCommand.Of(f => f.Segments?.Node)),
+        new("macho universal", "Universal Binaryの中身", UniversalCommand.Run),
     ];
 
```

`MachOFile`の「窓を受け取るコンストラクター」では、`With(Endian.Little)`でエンディアンを切り替えています。

## 確かめる

```text
> binlens macho universal samples/macho/libadd-universal
00000000     1C  Universalヘッダー
00000000      4    magic = 0xCAFEBABE FAT_MAGIC
00000004      4    nfat_arch = 0x1
00000008      4    [0] cputype = 0x100000C ARM64
0000000C      4    cpusubtype = 0x0
00000010      4    offset = 0x4000 （ファイルオフセット）
00000014      4    size = 0x8350 (33616)
00000018      4    align = 0xE （2の14乗）
00004000     20    Mach-Oヘッダー
00004000      4      magic = 0xFEEDFACF MH_MAGIC_64
00004004      4      cputype = 0x100000C ARM64
00004008      4      cpusubtype = 0x0
0000400C      4      filetype = 0x6 MH_DYLIB
00004010      4      ncmds = 0xE (14)
00004014      4      sizeofcmds = 0x320 (800)
00004018      4      flags = 0x100085 NOUNDEFS | DYLDLINK | TWOLEVEL | NO_REEXPORTED_DYLIBS
0000401C      4      reserved = 0x0
00004020     E8      [0] = LC_SEGMENT_64
00004020      4        cmd = 0x19 LC_SEGMENT_64
00004024      4        cmdsize = 0xE8 (232)
```

（出力は抜粋）

中のヘッダーの位置が`0x4000`と、ファイル全体での値になっています。

```text
> llvm-objdump --macho --universal-headers samples/macho/libadd-universal
Fat headers
fat_magic FAT_MAGIC
nfat_arch 1
architecture arm64
    cputype CPU_TYPE_ARM64
    cpusubtype CPU_SUBTYPE_ARM64_ALL
    capabilities 0x0
    offset 16384
    size 33616
    align 2^14 (16384)
```

**`src/Binlens.Tests/UniversalTests.cs`**

```csharp
// 第39章
using System.Buffers.Binary;
using Binlens.Core;
using Binlens.Core.MachO;

namespace Binlens.Tests;

public class UniversalTests
{
    /// <summary>中身を4096バイト境界に並べた、Universal Binaryを組み立てる。</summary>
    public static byte[] Build(params (uint Cpu, uint Subtype, byte[] Content)[] items)
    {
        const int alignment = 0x1000;
        var header = new byte[8 + items.Length * 20];
        void Put(int at, uint value) => BinaryPrimitives.WriteUInt32BigEndian(header.AsSpan(at), value);
        Put(0, 0xCAFEBABE);
        Put(4, (uint)items.Length);
        var output = new MemoryStream();
        int next = alignment;
        for (int i = 0; i < items.Length; i++)
        {
            var (cpu, subtype, content) = items[i];
            uint[] fields = [cpu, subtype, (uint)next, (uint)content.Length, 12];
            for (int f = 0; f < 5; f++) Put(8 + i * 20 + f * 4, fields[f]);
            output.Position = next;
            output.Write(content);
            next = (next + content.Length + alignment - 1) / alignment * alignment;
        }
        output.Position = 0;
        output.Write(header);
        return output.ToArray();
    }

    private static readonly byte[] Library = SampleFiles.Read("macho/libadd.dylib");

    [Fact]
    public void 中身の位置はファイル全体で数える()
    {
        byte[] data = Build((0x0100000C, 0, Library));
        Assert.Equal(FileKind.Universal, FileIdentifier.Identify(data).Kind);
        var inner = new MachOFile(Assert.Single(new UniversalFile(data).Slices).View);
        Assert.Equal(0x1000, inner.Header!.Node.Offset);
    }

    [Fact]
    public void 複数の項目を区別する()
    {
        // 中身は同じで、2つ目の目録だけをarm64e（サブタイプ2）と書いたもの。
        var file = new UniversalFile(Build((0x0100000C, 0, Library), (0x0100000C, 2, Library)));
        Assert.Equal([0u, 2u], file.Slices.Select(s => s.CpuSubtype));
        Assert.Empty(file.Diagnostics.Items);
    }

    [Fact]
    public void ヘッダーと重なる中身は診断になる()
    {
        byte[] data = SampleFiles.Patch(Build((0x0100000C, 0, Library)), 16, 0, 0, 0, 0);
        var file = new UniversalFile(data);
        Assert.Empty(file.Slices);
        Assert.NotEmpty(file.Diagnostics.Items);
    }
}
```

```text
> dotnet test src/Binlens.Tests
成功: 129、失敗: 0、スキップ: 0
```

## 壊してみる

中身の位置を`0x4000`から`0x10`に変えます。**予想**：目録自身と重なるので、中身として読まず、診断が出ます。

```powershell
.\samples\patch.ps1 samples/macho/libadd-universal 0x10 "00 00 00 10"
```

元の値は`00 00 40 00`です。

```text
> binlens macho universal patched.bin
00000000     1C  Universalヘッダー
00000000      4    magic = 0xCAFEBABE FAT_MAGIC
00000004      4    nfat_arch = 0x1
00000008      4    [0] cputype = 0x100000C ARM64
0000000C      4    cpusubtype = 0x0
00000010      4    offset = 0x10 （ファイルオフセット）
00000014      4    size = 0x8350 (33616)
00000018      4    align = 0xE （2の14乗）
診断 [0x10] [0]: 中身がヘッダーと重なっています
```

この検査がないと、目録が目録自身を中身として含む、奇妙な構造を受け入れてしまいます。

## まとめ

- Universal Binaryは、完全なMach-Oを並べて目録を付けたものです。
- 目録はビッグエンディアン、中身はリトルエンディアンです。
- 中の位置は、中身の先頭から数えます。

## 演習

1. **基本**：中身が2つあるとき、目録全体のサイズは何バイトですか。
2. **応用**：中身のMach-Oで`fileoff`が`0x4000`のセグメントは、`libadd-universal`のどこにありますか。
3. **発展**：第26章のArm64Xと、Universal Binaryの方式を比べ、それぞれの利点を挙げてください。

<details>
<summary>解答例</summary>

1. `8 + 20 × 2 = 48`バイトです。
2. `0x4000 + 0x4000 = 0x8000`です。
3. Universal Binaryは、仕組みが単純で、個々の中身を変更せずに済みます。Arm64Xは、1つのプロセスの中で2種類の命令を混ぜて使え、共通のデータを二重に持たずに済みます。

</details>

## 次の章へ

中身の読み方に戻ります。次は、シンボル表と、依存するライブラリの一覧です。

## 参照した情報源

- Apple `mach-o/fat.h` https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/fat.h
- 「The Java Virtual Machine Specification」4.1 https://docs.oracle.com/javase/specs/jvms/se21/html/jvms-4.html
