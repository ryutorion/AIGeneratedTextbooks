// 第6章 構造体を先頭から順に読む
namespace Binlens.Core;

/// <summary>範囲を最初に1回確かめ、そのあとフィールドを順に読みながら項目の木を作る。</summary>
public sealed class StructReader
{
    private readonly ByteView _view;
    private readonly long _start;
    private readonly long _size;
    private long _next;

    public Node Node { get; }
    public long Remaining => _size - _next;

    private StructReader(ByteView view, long start, long size, string name)
    {
        (_view, _start, _size) = (view, start, size);
        Node = new Node(name, view.Origin + start, size);
    }

    /// <summary>構造体全体がファイルに収まらなければ、診断を残して null を返す。</summary>
    public static StructReader? Open(ByteView view, long offset, long size, string name) =>
        view.TryGet(offset, size, name, out _) ? new StructReader(view, offset, size, name) : null;

    public Field<byte> U8(string name, Func<ulong, string>? describe = null)
    { var (v, at) = Next(name, 1, describe); return new((byte)v, at, 1); }

    public Field<ushort> U16(string name, Func<ulong, string>? describe = null)
    { var (v, at) = Next(name, 2, describe); return new((ushort)v, at, 2); }

    public Field<uint> U32(string name, Func<ulong, string>? describe = null)
    { var (v, at) = Next(name, 4, describe); return new((uint)v, at, 4); }

    public Field<ulong> U64(string name, Func<ulong, string>? describe = null)
    { var (v, at) = Next(name, 8, describe); return new(v, at, 8); }

    /// <summary>32ビット版では4バイト、64ビット版では8バイトになるフィールド。</summary>
    public Field<ulong> Native(string name, bool is64, Func<ulong, string>? describe = null)
    { int size = is64 ? 8 : 4; var (v, at) = Next(name, size, describe); return new(v, at, size); }

    public ReadOnlySpan<byte> Bytes(string name, int length, Func<byte[], string>? describe = null)
    {
        long at = _next;
        if (length < 0 || length > Remaining || !_view.TryGet(_start + at, length, name, out var bytes))
        {
            _view.Report(_start + at, name, "構造体のサイズを超えて読もうとしました");
            return default;
        }
        _next += length;
        string text = describe is null ? Preview(bytes) : describe(bytes.ToArray());
        Node.Add(new Node(name, _view.Origin + _start + at, length, text));
        return bytes;
    }

    private (ulong Value, long Offset) Next(string name, int size, Func<ulong, string>? describe)
    {
        long at = _next;
        long absolute = _view.Origin + _start + at;
        if (size > Remaining || _view.ReadUInt(_start + at, size, name) is not { } value)
        {
            _view.Report(_start + at, name, "構造体のサイズを超えて読もうとしました");
            return (0, absolute);
        }
        _next += size;
        string text = $"0x{value:X}";
        if (describe is null) { if (value > 9) text += $" ({value})"; }
        else if (describe(value) is { Length: > 0 } note) text += $" {note}";
        Node.Add(new Node(name, absolute, size, text));
        return (value, absolute);
    }

    private static string Preview(ReadOnlySpan<byte> bytes) =>
        Convert.ToHexString(bytes[..Math.Min(bytes.Length, 16)]) + (bytes.Length > 16 ? "..." : "");
}
