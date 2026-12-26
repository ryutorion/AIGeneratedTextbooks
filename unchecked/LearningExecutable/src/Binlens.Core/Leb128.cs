// 第41章 可変長整数（ULEB128 / SLEB128）
namespace Binlens.Core;

public static class Leb128
{
    /// <summary>符号なし。読めたら at を次の位置に進める。end を超える、または64ビットに収まらなければ null。</summary>
    public static ulong? ReadUnsigned(ByteView view, ref long at, long end, string what)
    {
        long start = at;
        ulong result = 0;
        for (int shift = 0; ; shift += 7)
        {
            if (at >= end) { view.Report(start, what, "可変長整数が途中で終わっています"); return null; }
            if (view.ReadUInt(at, 1, what) is not { } b) return null;
            at++;
            ulong part = b & 0x7F;
            // 10バイト目（shift 63）に入るのは1ビットだけ。
            if (shift > 63 || shift == 63 && part > 1)
            {
                view.Report(start, what, "可変長整数が64ビットに収まりません");
                return null;
            }
            result |= part << shift;
            if ((b & 0x80) == 0) return result;
        }
    }

    /// <summary>符号つき。最後のバイトのビット6を、残りの上位ビットへ広げる。</summary>
    public static long? ReadSigned(ByteView view, ref long at, long end, string what)
    {
        long start = at;
        long result = 0;
        for (int shift = 0; ;)
        {
            if (at >= end) { view.Report(start, what, "可変長整数が途中で終わっています"); return null; }
            if (view.ReadUInt(at, 1, what) is not { } b) return null;
            at++;
            if (shift > 63 || shift == 63 && b is not (0x00 or 0x7F))
            {
                view.Report(start, what, "可変長整数が64ビットに収まりません");
                return null;
            }
            result |= (long)(b & 0x7F) << shift;
            shift += 7;
            if ((b & 0x80) != 0) continue;
            return shift < 64 && (b & 0x40) != 0 ? result | -1L << shift : result;
        }
    }
}
