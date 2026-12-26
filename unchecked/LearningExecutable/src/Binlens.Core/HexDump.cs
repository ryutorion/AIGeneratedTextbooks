// 第3章 16進ダンプ
using System.Text;

namespace Binlens.Core;

public static class HexDump
{
    public const int BytesPerLine = 16;

    /// <summary>1行分（最大16バイト）を「オフセット｜16進｜文字」の形にする。</summary>
    public static string FormatLine(long offset, ReadOnlySpan<byte> bytes)
    {
        var line = new StringBuilder();
        line.Append($"{offset:X8} ");
        for (int i = 0; i < BytesPerLine; i++)
        {
            if (i == 8) line.Append(' ');
            line.Append(i < bytes.Length ? $" {bytes[i]:X2}" : "   ");
        }
        line.Append("  ");
        foreach (byte b in bytes)
            line.Append(b is >= 0x20 and < 0x7F ? (char)b : '.');
        return line.ToString();
    }

    public static IEnumerable<string> FormatLines(byte[] data, long offset, long length)
    {
        long start = Math.Clamp(offset, 0, data.Length);
        long end = start + Math.Clamp(length, 0, data.Length - start);
        for (long at = start; at < end; at += BytesPerLine)
        {
            int count = (int)Math.Min(BytesPerLine, end - at);
            yield return FormatLine(at, data.AsSpan((int)at, count));
        }
    }
}
