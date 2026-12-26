// 第47章 3形式に共通するモデル
namespace Binlens.Core.Model;

/// <summary>ファイルの一部分を、どんな権限でメモリのどこに置くか。</summary>
public sealed record MappedRegion(string Name, long FileOffset, ulong FileSize, ulong Address, ulong MemorySize, string Access);

/// <summary>
/// 依存の1件。Library が null なのは「どのライブラリかは書かれていない」という意味で、読み取りの失敗ではない。
/// </summary>
public sealed record ImportedName(string? Library, string Name);

/// <summary>公開する名前の1件。Forward は、別の場所への転送や再エクスポート。</summary>
public sealed record ExportedName(string Name, ulong Address, string? Forward);

/// <summary>3形式に共通して意味を持つ事実だけを集めた要約。形式固有の事実は Notes に文章で残す。</summary>
public sealed record BinarySummary(
    string Format, string Cpu, string Kind,
    IReadOnlyList<MappedRegion> Regions,
    IReadOnlyList<string> Libraries,
    IReadOnlyList<ImportedName> Imports,
    IReadOnlyList<ExportedName> Exports,
    int FixupCount,
    IReadOnlyList<string> Notes,
    Diagnostics Diagnostics);
