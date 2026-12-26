// 第18章 TLSディレクトリ
namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    /// <summary>VAからImageBaseを引いてRVAにする。範囲外なら null。</summary>
    public uint? VaToRva(ulong va) =>
        Optional is { } o && va >= o.ImageBase && va - o.ImageBase <= uint.MaxValue
            ? (uint)(va - o.ImageBase) : null;

    private static string DescribeVa(ulong va) => va == 0 ? "（なし）" : "（VA）";

    public Node? Tls => field ??= ReadTls();

    private Node? ReadTls()
    {
        if (Directory(DirectoryKind.Tls) is not { } dir || Optional is null) return null;
        bool is64 = Optional.Is64;
        if (OpenRva(dir.Address, is64 ? 40 : 24, "TLSディレクトリ") is not { } r) return null;
        ulong start = r.Native("StartAddressOfRawData", is64, DescribeVa);
        ulong end = r.Native("EndAddressOfRawData", is64, DescribeVa);
        r.Native("AddressOfIndex", is64, DescribeVa);
        ulong callbacks = r.Native("AddressOfCallBacks", is64, DescribeVa);
        r.U32("SizeOfZeroFill");
        r.U32("Characteristics");

        if (start != 0 && VaToRva(start) is { } dataRva && end >= start
            && MapRva(dataRva, "TLSの初期値") is >= 0 and var dataAt
            && _view.Contains(dataAt, ByteView.ToOffset(end - start)))
            r.Node.Add(new Node("初期値のひな型", dataAt, (long)(end - start)));

        if (callbacks == 0) return r.Node;
        if (VaToRva(callbacks) is not { } rva || MapRva(rva, "TLSコールバック") is not (>= 0 and var at))
            return r.Node;
        int size = is64 ? 8 : 4;
        for (int i = 0; _view.ReadUInt(at + i * size, size, "TLSコールバック") is { } va and not 0; i++)
            r.Node.Add(new Node($"コールバック[{i}]", at + i * size, size, $"VA 0x{va:X}"));
        return r.Node;
    }
}
