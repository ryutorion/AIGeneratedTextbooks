// 第49章 ファジング
using System.Diagnostics;
using Binlens.Core;
using Binlens.Core.Elf;
using Binlens.Core.MachO;
using Binlens.Core.Pe;

namespace Binlens.Tests;

public class FuzzTests
{
    public static TheoryData<string> Seeds => new(
        "pe/x64/app.exe", "pe/x64/mathlib.dll", "pe/x86/mathlib.dll", "pe/arm64/mathlib.dll", "pe/arm64x/mathlib.dll",
        "elf/main", "elf/main-nosections", "elf/libadd.so", "elf/libadd-32.so", "elf/libadd-be.so", "elf/libadd-relr.so", "elf/lib.o",
        "macho/main", "macho/main-old", "macho/libadd.dylib", "macho/lib.o");

    /// <summary>すべての読み取りを実行し、得られた項目の木を返す。</summary>
    private static (List<Node> Roots, Diagnostics Diagnostics) ReadEverything(byte[] data, string seed)
    {
        Node?[] roots;
        Diagnostics diagnostics;
        if (seed.StartsWith("pe/"))
        {
            var f = new PeFile(data);
            diagnostics = f.Diagnostics;
            roots = [f.Dos?.Node, f.Rich, f.Coff?.Node, f.Optional?.Node, f.Directories?.Node, f.Sections?.Node,
                f.Imports?.Node, f.Exports?.Node, f.Relocations?.Node, f.Resources, f.Tls, f.Unwind, f.Debug?.Node,
                f.LoadConfig?.Node, f.Signature, f.Cli?.Node, f.Metadata?.Node, f.Hybrid];
        }
        else if (seed.StartsWith("elf/"))
        {
            var f = new ElfFile(data);
            diagnostics = f.Diagnostics;
            roots = [f.Header?.Node, f.Segments?.Node, f.Sections?.Node, f.SymbolTables, f.Dynamic?.Node, f.Hash?.Node,
                f.Versions?.Node, f.Relocations?.Node, f.Plt, f.Kind.Node];
            foreach (string _ in f.Lookup("add")) { }
        }
        else
        {
            var f = new MachOFile(data);
            diagnostics = f.Diagnostics;
            roots = [f.Header?.Node, f.Segments?.Node, f.Symbols?.Node, f.Dylibs.Node, f.DyldInfo?.Node,
                f.ChainedFixups?.Node, f.Exports?.Node, f.CodeSignature];
        }
        return ([.. roots.OfType<Node>()], diagnostics);
    }

    /// <summary>1〜4か所を、壊れ方として意味のある値に変える。先頭ほど選ばれやすくする。</summary>
    private static byte[] Mutate(byte[] original, Random random)
    {
        byte[] data = [.. original];
        for (int i = random.Next(1, 5); i > 0; i--)
        {
            int limit = random.Next(3) == 0 ? data.Length : Math.Min(data.Length, 0x600);
            int at = random.Next(limit - 4);
            switch (random.Next(4))
            {
                case 0: data[at] = (byte)random.Next(256); break;
                case 1: data[at] ^= (byte)(1 << random.Next(8)); break;
                case 2: BitConverter.TryWriteBytes(data.AsSpan(at), 0xFFFFFFFF); break;
                default: BitConverter.TryWriteBytes(data.AsSpan(at), random.Next(0x200)); break;
            }
        }
        return random.Next(20) == 0 ? data[..random.Next(data.Length)] : data; // ときどき途中で切る
    }

    [Theory]
    [MemberData(nameof(Seeds))]
    public void 壊れた入力でも性質を守る(string seed)
    {
        byte[] original = SampleFiles.Read(seed);
        int count = int.TryParse(Environment.GetEnvironmentVariable("BINLENS_FUZZ"), out int c) ? c : 300;
        for (int n = 0; n < count; n++)
        {
            byte[] data = Mutate(original, new Random(n)); // 番号から同じ入力を再現できる
            var watch = Stopwatch.StartNew();
            try
            {
                var (roots, diagnostics) = ReadEverything(data, seed); // 性質1：例外を出さない
                foreach (Node node in roots.SelectMany(r => r.Descendants().Prepend(r)))
                    Assert.True(node.Length == 0 || node.Offset >= 0 && node.Offset + node.Length <= data.Length,
                        $"{node.Name}の位置がファイルの外です"); // 性質2：項目は必ずファイルの中を指す
                Assert.InRange(diagnostics.Items.Count, 0, Diagnostics.MaxCount);
            }
            catch (Exception e)
            {
                throw new Exception($"{seed} の変異 {n} で失敗", e);
            }
            Assert.True(watch.ElapsedMilliseconds < 5000, $"{seed} の変異 {n} に{watch.ElapsedMilliseconds}ミリ秒"); // 性質3
        }
    }
}
