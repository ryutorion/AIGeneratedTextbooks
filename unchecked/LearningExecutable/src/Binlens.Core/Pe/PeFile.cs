// 第8章 PEファイルの入口：DOSヘッダーとPEシグネチャ
namespace Binlens.Core.Pe;

public sealed record DosHeader(Node Node, long PeOffset);

/// <summary>PEファイル。章ごとに、このクラスへ読み取り部分（partial）を足していく。</summary>
public sealed partial class PeFile
{
    private readonly ByteView _view;

    public PeFile(ReadOnlyMemory<byte> data) =>
        _view = new ByteView(data, Endian.Little, Diagnostics);

    public Diagnostics Diagnostics { get; } = new();

    /// <summary>DOSヘッダー。PEシグネチャまでたどれなければ null。</summary>
    public DosHeader? Dos => field ??= ReadDos();

    private DosHeader? ReadDos()
    {
        if (StructReader.Open(_view, 0, 0x40, "DOSヘッダー") is not { } r) return null;
        ushort magic = r.U16("e_magic", v => v == 0x5A4D ? "\"MZ\"" : "");
        foreach (string name in (string[])["e_cblp", "e_cp", "e_crlc", "e_cparhdr", "e_minalloc",
            "e_maxalloc", "e_ss", "e_sp", "e_csum", "e_ip", "e_cs", "e_lfarlc", "e_ovno"])
            r.U16(name);
        r.Bytes("e_res", 8);
        r.U16("e_oemid");
        r.U16("e_oeminfo");
        r.Bytes("e_res2", 20);
        uint lfanew = r.U32("e_lfanew");
        if (magic != 0x5A4D) { _view.Report(0, "e_magic", "\"MZ\"ではありません"); return null; }

        if (StructReader.Open(_view, lfanew, 4, "PEシグネチャ") is not { } s) return null;
        uint signature = s.U32("Signature", v => v == 0x4550 ? "\"PE\\0\\0\"" : "");
        r.Node.Add(s.Node);
        if (signature == 0x4550) return new DosHeader(r.Node, lfanew);
        _view.Report(lfanew, "PEシグネチャ", "\"PE\\0\\0\"ではありません");
        return null;
    }
}
