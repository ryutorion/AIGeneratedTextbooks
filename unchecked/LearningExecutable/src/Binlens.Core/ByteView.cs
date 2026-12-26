// 第5章 境界検査つきの読み取り
using System.Text;

namespace Binlens.Core;

/// <summary>ファイル全体、またはその一部分を、境界を確かめながら読む窓。</summary>
public sealed class ByteView(
    ReadOnlyMemory<byte> data, Endian endian, Diagnostics diagnostics, long origin = 0)
{
    public Endian Endian => endian;
    public Diagnostics Diagnostics => diagnostics;
    /// <summary>この窓の先頭が、ファイル全体では何バイト目にあたるか。</summary>
    public long Origin => origin;
    public long Length => data.Length;

    /// <summary>加算を使わずに範囲を確かめる。offset + length は桁あふれするかもしれない。</summary>
    public bool Contains(long offset, long length) =>
        offset >= 0 && length >= 0 && offset <= Length && length <= Length - offset;

    public bool TryGet(long offset, long length, string what, out ReadOnlySpan<byte> bytes)
    {
        bytes = default;
        if (!Contains(offset, length))
        {
            Report(offset, what, $"{length}バイト必要ですが、範囲（0x{Length:X}バイト）に収まりません");
            return false;
        }
        if (!diagnostics.Budget.Spend(length)) { Report(offset, what, ReadBudget.Message); return false; } // 第49章
        bytes = data.Span.Slice((int)offset, (int)length);
        return true;
    }

    public ulong? ReadUInt(long offset, int size, string what) =>
        TryGet(offset, size, what, out var bytes) ? Integers.Read(bytes, endian) : null;

    /// <summary>0で終わる文字列を読む。終端がなければ診断を残して null を返す。</summary>
    public string? ReadCString(long offset, string what, int maxLength = 4096)
    {
        if (!Contains(offset, 1)) { Report(offset, what, "文字列の位置が範囲外です"); return null; }
        long limit = Math.Min(maxLength, Length - offset);
        ReadOnlySpan<byte> rest = data.Span.Slice((int)offset, (int)limit);
        int end = rest.IndexOf((byte)0);
        if (end < 0) { Report(offset, what, "文字列の終端が見つかりません"); return null; }
        if (!diagnostics.Budget.Spend(end)) { Report(offset, what, ReadBudget.Message); return null; } // 第49章
        return Encoding.UTF8.GetString(rest[..end]);
    }

    public ByteView? Slice(long offset, long length, string what) =>
        TryGet(offset, length, what, out _)
            ? new ByteView(data.Slice((int)offset, (int)length), endian, diagnostics, origin + offset)
            : null;

    public ByteView With(Endian other) => new(data, other, diagnostics, origin);

    /// <summary>範囲外にはみ出す長さを、ファイルに収まるところまで縮める。</summary> // 第49章
    public long Fit(long offset, long length) => Math.Clamp(length, 0, Math.Max(0, Length - offset)); // 第49章

    public void Report(long offset, string where, string why) =>
        diagnostics.Add(origin + offset, where, why);

    /// <summary>64ビットの値を位置として使う。大きすぎる値は、必ず範囲外になる -1 にする。</summary>
    public static long ToOffset(ulong value) => value <= long.MaxValue ? (long)value : -1;

    /// <summary>個数×1件のサイズ。桁あふれするときは、必ず範囲外になる -1 を返す。</summary>
    public static long TableSize(ulong count, int entrySize) =>
        count <= (ulong)(long.MaxValue / entrySize) ? (long)count * entrySize : -1;
}
