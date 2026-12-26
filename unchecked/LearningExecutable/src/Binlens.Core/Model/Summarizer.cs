// 第47章 各形式から共通モデルへの変換
using Binlens.Core.Elf;
using Binlens.Core.MachO;
using Binlens.Core.Pe;

namespace Binlens.Core.Model;

public static class Summarizer
{
    public static BinarySummary? Summarize(ReadOnlyMemory<byte> data) => FileIdentifier.Identify(data).Kind switch
    {
        FileKind.Pe => FromPe(new PeFile(data)),
        FileKind.Elf => FromElf(new ElfFile(data)),
        FileKind.MachO => FromMachO(new MachOFile(data)),
        _ => null, // Universal Binaryは「複数のバイナリの入れ物」なので、1つの要約にはしない
    };

    private static string Access(bool read, bool write, bool execute) =>
        $"{(read ? "R" : "-")}{(write ? "W" : "-")}{(execute ? "X" : "-")}";

    public static BinarySummary FromPe(PeFile f)
    {
        ulong imageBase = f.Optional?.ImageBase ?? 0;
        var notes = new List<string> { "位置はImageBaseからの相対（RVA）で記録される" };
        if (f.Cli is not null) notes.Add(".NETアセンブリ（マネージドコードを含む）");
        if (f.Hybrid is { } hybrid) notes.Add($"ハイブリッド: {hybrid.Value}");
        if (f.Signature is not null) notes.Add("署名: Authenticode（ファイル全体で1つのハッシュ）");
        var imports = f.Imports?.Dlls ?? [];
        return new BinarySummary("PE", f.Coff is { } c ? PeFile.MachineName(c.Machine) : "",
            f.Coff?.IsDll == true ? "ライブラリ" : "実行ファイル",
            [.. (f.Sections?.Items ?? []).Select(s => new MappedRegion(s.Name, s.RawPointer,
                Math.Min(s.RawSize, s.VirtualSize), imageBase + s.VirtualAddress, s.VirtualSize,
                Access((s.Characteristics & 0x40000000) != 0, (s.Characteristics & 0x80000000) != 0,
                    (s.Characteristics & 0x20000000) != 0)))],
            [.. imports.Select(d => d.Name)],
            [.. imports.SelectMany(d => d.Functions.Select(x => new ImportedName(d.Name, x.Name ?? $"#{x.Ordinal}")))],
            [.. (f.Exports?.Items ?? []).Select(e => new ExportedName(
                e.Names.FirstOrDefault() ?? $"#{e.Ordinal}", imageBase + e.Rva, e.Forwarder))],
            f.Relocations?.Items.Count ?? 0, notes, f.Diagnostics);
    }

    public static BinarySummary FromElf(ElfFile f)
    {
        var symbols = f.DynamicSymbols.Skip(1).Where(s => s.Name.Length > 0).ToList();
        var notes = new List<string> { "インポートに、提供元のライブラリ名は書かれていない" };
        if (f.Sections is null) notes.Add("セクションヘッダーなし");
        if (f.Versions is not null) notes.Add("シンボルのバージョンあり");
        return new BinarySummary("ELF", ElfFile.MachineName(f.Header?.Machine ?? 0), f.Kind.Description,
            [.. (f.Segments?.Items ?? []).Where(s => s.Type == ElfFile.PtLoad).Select(s => new MappedRegion(
                "PT_LOAD", ByteView.ToOffset(s.Offset), s.FileSize, s.Address, s.MemorySize,
                Access((s.Flags & 4) != 0, (s.Flags & 2) != 0, (s.Flags & 1) != 0)))],
            f.Dynamic?.Needed ?? [],
            [.. symbols.Where(s => !s.IsDefined).Select(s => new ImportedName(null, s.Name))],
            [.. symbols.Where(s => s.IsDefined).Select(s => new ExportedName(s.Name, s.Value, null))],
            f.Relocations?.Items.Count ?? 0, notes, f.Diagnostics);
    }

    public static BinarySummary FromMachO(MachOFile f)
    {
        IReadOnlyList<string> libraries = f.Dylibs.Names;
        var notes = new List<string> { "インポートごとに、依存ライブラリの番号が付く（2レベル名前空間）" };
        if (f.ChainedFixups is not null) notes.Add("書き換え: chained fixups");
        else if (f.DyldInfo is not null) notes.Add("書き換え: オペコード（旧方式）");
        if (f.CodeSignature is not null) notes.Add("署名: コード署名（ページごとのハッシュ）");
        IReadOnlyList<MachOFixup> fixups = f.ChainedFixups?.Fixups ?? f.DyldInfo?.Fixups ?? [];
        return new BinarySummary("Mach-O", MachOFile.CpuName(f.Header?.CpuType ?? 0),
            f.Header?.FileType switch { 2 => "実行ファイル", 6 => "ライブラリ", 1 => "再配置可能ファイル（.o）", _ => "その他" },
            [.. (f.Segments?.Items ?? []).Where(s => s.MemorySize != 0).Select(s => new MappedRegion(
                s.Name, ByteView.ToOffset(s.FileOffset), s.FileSize, s.Address, s.MemorySize,
                Access((s.Protection & 1) != 0, (s.Protection & 2) != 0, (s.Protection & 4) != 0)))],
            libraries,
            [.. fixups.Where(x => x.Symbol is not null).DistinctBy(x => x.Symbol).Select(x => new ImportedName(
                libraries.ElementAtOrDefault(x.Library - 1), x.Symbol!))],
            [.. (f.Exports?.Items ?? []).Select(e => new ExportedName(e.Name, e.Address, e.ReexportedAs))],
            fixups.Count, notes, f.Diagnostics);
    }
}
