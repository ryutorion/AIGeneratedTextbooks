// 第45章 コード署名の構造とページハッシュの照合
using System.Security.Cryptography;

namespace Binlens.Core.MachO;

public sealed partial class MachOFile
{
    private static readonly Func<ulong, string> BlobName = Names.Of(
        (0xFADE0CC0, "SuperBlob"), (0xFADE0C02, "CodeDirectory"), (0xFADE0C01, "Requirements"),
        (0xFADE7171, "Entitlements"), (0xFADE7172, "Entitlements（DER）"), (0xFADE0B01, "CMS署名"));

    public Node? CodeSignature => field ??= ReadCodeSignature();

    private Node? ReadCodeSignature()
    {
        // Mach-O本体はリトルエンディアンでも、署名の構造はビッグエンディアン。
        if (OpenLinkEdit(LcCodeSignature, "コード署名")?.With(Endian.Big) is not { } area) return null;
        if (area.ReadUInt(8, 4, "blobの個数") is not { } count
            || StructReader.Open(area, 0, 12 + (long)count * 8, "SuperBlob") is not { } r) return null;
        if (r.U32("magic", BlobName) != 0xFADE0CC0) { area.Report(0, "magic", "SuperBlobではありません"); return null; }
        r.U32("length");
        r.U32("count");
        for (ulong i = 0; i < count; i++)
        {
            r.U32($"[{i}] type", Names.Of((0, "CodeDirectory"), (2, "Requirements"), (5, "Entitlements"),
                (7, "Entitlements（DER）"), (0x1000, "別のハッシュ方式のCodeDirectory"), (0x10000, "CMS署名")));
            uint offset = r.U32("offset", _ => "（SuperBlobからの相対）");
            Node owner = r.Node.Children[^1];
            if (area.ReadUInt(offset, 4, "blobのmagic") is not { } magic
                || area.ReadUInt(offset + 4L, 4, "blobの長さ") is not { } length
                || area.Slice(offset, (long)length, BlobName(magic)) is not { } blob) continue;
            if (magic == 0xFADE0C02) ReadCodeDirectory(blob, owner);
            else owner.Add(new Node(BlobName(magic), blob.Origin, blob.Length));
        }
        return r.Node;
    }

    private void ReadCodeDirectory(ByteView blob, Node parent)
    {
        if (StructReader.Open(blob, 0, 44, "CodeDirectory") is not { } r) return;
        parent.Add(r.Node);
        r.U32("magic", BlobName);
        r.U32("length");
        r.U32("version");
        r.U32("flags", Names.Flags((2, "ADHOC"), (0x10000, "RUNTIME"), (0x20000, "LINKER_SIGNED")));
        uint hashOffset = r.U32("hashOffset", _ => "（CodeDirectoryからの相対）");
        uint identifier = r.U32("identOffset", v => blob.ReadCString((long)v, "識別子") ?? "");
        uint special = r.U32("nSpecialSlots");
        uint slots = r.U32("nCodeSlots");
        uint limit = r.U32("codeLimit", _ => "（ここまでが署名の対象）");
        byte hashSize = r.U8("hashSize");
        byte hashType = r.U8("hashType", Names.Of((1, "SHA-1"), (2, "SHA-256"), (3, "SHA-256（20バイトに短縮）"), (4, "SHA-384")));
        r.U8("platform");
        byte pageShift = r.U8("pageSize", v => $"（2の{v}乗バイト）");
        r.U32("spare2");

        // 特別なスロットは、hashOffsetより手前に番号の大きい順で並ぶ。
        if (special > 0 && blob.TryGet(hashOffset - special * (long)hashSize, special * (long)hashSize, "特別なスロット", out _))
            r.Node.Add(new Node("特別なスロット", blob.Origin + hashOffset - special * (long)hashSize,
                special * (long)hashSize, $"{special}個"));
        if (hashType is not (1 or 2 or 3) || pageShift is 0 or > 24 || hashSize == 0) return;
        if (!blob.TryGet(hashOffset, slots * (long)hashSize, "ページのハッシュ", out var stored)) return;
        var table = new Node("ページのハッシュ", blob.Origin + hashOffset, slots * (long)hashSize);
        r.Node.Add(table);
        long pageSize = 1L << pageShift;
        int matched = 0;
        for (uint i = 0; i < slots; i++)
        {
            long from = i * pageSize, length = Math.Min(pageSize, limit - from);
            if (length <= 0 || !_view.TryGet(from, length, "署名の対象ページ", out var page)) break;
            byte[] actual = hashType == 1 ? SHA1.HashData(page) : SHA256.HashData(page);
            bool same = hashSize <= actual.Length
                && stored.Slice((int)i * hashSize, hashSize).SequenceEqual(actual.AsSpan(0, hashSize));
            if (same) matched++;
            table.Add(new Node($"ページ{i}", blob.Origin + hashOffset + i * (long)hashSize, hashSize,
                $"0x{from:X}+0x{length:X} {(same ? "一致" : "不一致")}"));
        }
        table.Value = $"{slots}ページ中{matched}ページが一致";
    }
}
