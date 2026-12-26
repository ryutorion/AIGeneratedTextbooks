// 第23章 DER（ASN.1の符号化規則）の最小限の読み取り
namespace Binlens.Core.Pe;

/// <summary>タグ、長さ、中身でできた1要素。中身も同じ形の要素の並びになりうる。</summary>
public sealed record DerItem(byte Tag, long Start, long Length)
{
    /// <summary>位置 at にある要素を読む。end を超える要素は不正とする。</summary>
    public static DerItem? Read(ByteView view, long at, long end)
    {
        if (view.ReadUInt(at, 1, "DERのタグ") is not { } tag) return null;
        if (view.ReadUInt(at + 1, 1, "DERの長さ") is not { } length) return null;
        long start = at + 2;
        if (length >= 0x80) // 長い形式：下位7ビットが、長さを表すバイト数
        {
            int bytes = (int)(length & 0x7F);
            if (bytes is 0 or > 4 || !view.TryGet(start, bytes, "DERの長さ", out var raw))
            {
                view.Report(at, "DER", "扱えない長さの形式です");
                return null;
            }
            length = 0;
            foreach (byte b in raw) length = length << 8 | b;
            start += bytes;
        }
        if ((long)length > end - start) { view.Report(at, "DER", "要素が親の範囲を超えています"); return null; }
        return new DerItem((byte)tag, start, (long)length);
    }

    public List<DerItem> Children(ByteView view)
    {
        var items = new List<DerItem>();
        for (long at = Start; at < Start + Length;)
        {
            if (Read(view, at, Start + Length) is not { } item) break;
            items.Add(item);
            at = item.Start + item.Length;
        }
        return items;
    }

    /// <summary>添字をたどって子孫の要素を得る。途中で足りなければ null。</summary>
    public DerItem? Descend(ByteView view, params int[] path)
    {
        DerItem? item = this;
        foreach (int index in path)
            item = item?.Children(view).ElementAtOrDefault(index);
        return item;
    }
}
