// 第4章 エンディアンを明示した整数の読み取り
using System.Buffers.Binary;

namespace Binlens.Core;

public enum Endian { Little, Big }

public static class Integers
{
    /// <summary>1、2、4、8バイトの符号なし整数を読む。</summary>
    public static ulong Read(ReadOnlySpan<byte> bytes, Endian endian) => (bytes.Length, endian) switch
    {
        (1, _) => bytes[0],
        (2, Endian.Little) => BinaryPrimitives.ReadUInt16LittleEndian(bytes),
        (2, Endian.Big) => BinaryPrimitives.ReadUInt16BigEndian(bytes),
        (4, Endian.Little) => BinaryPrimitives.ReadUInt32LittleEndian(bytes),
        (4, Endian.Big) => BinaryPrimitives.ReadUInt32BigEndian(bytes),
        (8, Endian.Little) => BinaryPrimitives.ReadUInt64LittleEndian(bytes),
        (8, Endian.Big) => BinaryPrimitives.ReadUInt64BigEndian(bytes),
        _ => throw new ArgumentException($"整数のサイズは1、2、4、8のどれかです: {bytes.Length}"),
    };
}
