// 第23章 Authenticode署名の構造とハッシュの照合
using System.Security.Cryptography;

namespace Binlens.Core.Pe;

public sealed partial class PeFile
{
    public Node? Signature => field ??= ReadSignature();

    private Node? ReadSignature()
    {
        if (Directory(DirectoryKind.Certificate) is not { } dir) return null;
        // このディレクトリだけはRVAではない。MapRvaを通さず、そのまま使う。
        if (!_view.TryGet(dir.Address, dir.Size, "証明書テーブル", out _)) return null;
        var node = new Node("証明書テーブル", dir.Address, dir.Size);
        long end = (long)dir.Address + dir.Size;
        for (long at = dir.Address; at + 8 <= end;)
        {
            if (StructReader.Open(_view, at, 8, "WIN_CERTIFICATE") is not { } r) break;
            uint length = r.U32("dwLength");
            r.U16("wRevision", Names.Of((0x100, "1.0"), (0x200, "2.0")));
            ushort type = r.U16("wCertificateType", Names.Of((1, "X.509"), (2, "PKCS #7 SignedData")));
            node.Add(r.Node);
            if (length < 8 || length > end - at)
            {
                _view.Report(at, "WIN_CERTIFICATE", $"dwLength 0x{length:X}が証明書テーブルに収まりません");
                break;
            }
            if (type == 2) CompareDigest(at + 8, at + length, dir, r.Node);
            at += (length + 7L) & ~7L; // 次の項目は8バイト境界から始まる
        }
        return node;
    }

    private void CompareDigest(long start, long end, DataDirectory dir, Node node)
    {
        // ContentInfo → [0] → SignedData → contentInfo → [0] → SpcIndirectDataContent → DigestInfo
        DerItem? digestInfo = DerItem.Read(_view, start, end)?.Descend(_view, 1, 0, 2, 1, 0, 1);
        DerItem? oid = digestInfo?.Descend(_view, 0, 0);
        DerItem? digest = digestInfo?.Descend(_view, 1);
        if (oid is null || digest is null
            || !_view.TryGet(oid.Start, oid.Length, "ダイジェストのOID", out var oidBytes)
            || !_view.TryGet(digest.Start, digest.Length, "ダイジェスト", out var stored))
        {
            _view.Report(start, "PKCS #7", "署名されたハッシュを取り出せません");
            return;
        }
        HashAlgorithmName? algorithm = Convert.ToHexString(oidBytes) switch
        {
            "2B0E03021A" => HashAlgorithmName.SHA1,
            "608648016503040201" => HashAlgorithmName.SHA256,
            "608648016503040202" => HashAlgorithmName.SHA384,
            _ => null,
        };
        node.Add(new Node("署名されたハッシュ", digest.Start, digest.Length,
            $"{algorithm?.Name ?? "未対応の方式"} {Convert.ToHexString(stored)}"));
        if (algorithm is not { } name || ComputeAuthenticodeHash(name, dir) is not { } actual) return;
        node.Add("計算したハッシュ", $"{name.Name} {Convert.ToHexString(actual)}");
        node.Add("照合", stored.SequenceEqual(actual) ? "一致" : "不一致（署名後に変更されている）");
    }

    /// <summary>CheckSum、証明書のディレクトリ項目、証明書テーブルを除いた全体のハッシュ。</summary>
    private byte[]? ComputeAuthenticodeHash(HashAlgorithmName name, DataDirectory dir)
    {
        long checkSum = Optional!.CheckSumOffset;
        using var hash = IncrementalHash.CreateHash(name);
        (long From, long To)[] ranges =
        [
            (0, checkSum),
            (checkSum + 4, dir.EntryOffset),
            (dir.EntryOffset + 8, dir.Address),
            ((long)dir.Address + dir.Size, _view.Length),
        ];
        foreach (var (from, to) in ranges)
        {
            if (!_view.TryGet(from, to - from, "ハッシュの対象範囲", out var bytes)) return null;
            hash.AppendData(bytes);
        }
        return hash.GetHashAndReset();
    }
}
