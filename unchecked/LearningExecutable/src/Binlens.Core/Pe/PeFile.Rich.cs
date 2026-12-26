// 第8章 Richヘッダー：Microsoftのリンカーが残す、仕様が公開されていない構造
using System.Buffers.Binary;

namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    private const uint RichMark = 0x68636952; // "Rich"
    private const uint DansMark = 0x536E6144; // "DanS"

    public Node? Rich => field ??= ReadRich();

    private Node? ReadRich()
    {
        if (Dos is null || !_view.TryGet(0, Dos.PeOffset, "DOS領域", out var area)) return null;
        for (int end = 0x40; end + 8 <= area.Length; end += 4)
        {
            if (BinaryPrimitives.ReadUInt32LittleEndian(area[end..]) != RichMark) continue;
            uint key = BinaryPrimitives.ReadUInt32LittleEndian(area[(end + 4)..]);
            for (int start = end - 4; start >= 0x40; start -= 4)
            {
                if ((BinaryPrimitives.ReadUInt32LittleEndian(area[start..]) ^ key) != DansMark) continue;
                var node = new Node("Richヘッダー（非公開）", start, end + 8 - start, $"XORキー 0x{key:X8}");
                for (int at = start + 16; at + 8 <= end; at += 8)
                {
                    uint id = BinaryPrimitives.ReadUInt32LittleEndian(area[at..]) ^ key;
                    uint count = BinaryPrimitives.ReadUInt32LittleEndian(area[(at + 4)..]) ^ key;
                    node.Add(new Node("項目", at, 8,
                        $"製品ID 0x{id >> 16:X4}, ビルド {id & 0xFFFF}, 個数 {count}"));
                }
                return node;
            }
        }
        return null;
    }
}
