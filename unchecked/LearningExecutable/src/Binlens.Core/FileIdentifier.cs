// 第7章 ファイル形式の判別
namespace Binlens.Core;

public enum FileKind { Unknown, Dos, Pe, Elf, MachO, Universal, JavaClass }

public static class FileIdentifier
{
    public static (FileKind Kind, string Reason) Identify(ReadOnlyMemory<byte> data)
    {
        // 判別は「違った」が普通に起きるので、診断は捨てる。
        var little = new ByteView(data, Endian.Little, new Diagnostics());
        var big = little.With(Endian.Big);
        if (little.ReadUInt(0, 2, "MZ") == 0x5A4D) return IdentifyMz(little);
        return big.ReadUInt(0, 4, "マジック") switch
        {
            0x7F454C46 => (FileKind.Elf, "先頭が7F 45 4C 46"),
            0xCFFAEDFE => (FileKind.MachO, "先頭がCF FA ED FE（64ビット、リトルエンディアン）"),
            0xCEFAEDFE => (FileKind.MachO, "先頭がCE FA ED FE（32ビット、リトルエンディアン）"),
            0xFEEDFACF or 0xFEEDFACE => (FileKind.MachO, "先頭がFE ED FA ..（ビッグエンディアン）"),
            0xCAFEBABE or 0xCAFEBABF => IdentifyCafeBabe(big),
            _ => (FileKind.Unknown, "既知のマジックナンバーと一致しない"),
        };
    }

    private static (FileKind, string) IdentifyMz(ByteView view)
    {
        long at = (long)(view.ReadUInt(0x3C, 4, "e_lfanew") ?? 0);
        return view.ReadUInt(at, 4, "PEシグネチャ") == 0x00004550
            ? (FileKind.Pe, $"MZで始まり、0x{at:X}にPE\\0\\0がある")
            : (FileKind.Dos, "MZで始まるが、PEシグネチャがない");
    }

    /// <summary>CAFEBABEはJavaのクラスファイルと衝突する。次の4バイトと最初の項目で見分ける。</summary>
    private static (FileKind, string) IdentifyCafeBabe(ByteView view)
    {
        bool is64 = view.ReadUInt(0, 4, "マジック") == 0xCAFEBABF;
        ulong count = view.ReadUInt(4, 4, "個数") ?? 0;
        ulong offset = view.ReadUInt(16, is64 ? 8 : 4, "最初の位置") ?? ulong.MaxValue;
        ulong size = view.ReadUInt(is64 ? 24 : 20, is64 ? 8 : 4, "最初のサイズ") ?? ulong.MaxValue;
        bool fits = view.Contains(ByteView.ToOffset(offset), ByteView.ToOffset(size));
        if (count is > 0 and < 45 && fits)
            return (FileKind.Universal, $"CAFEBABEのあとの個数が{count}で、最初の中身が範囲内");
        ulong major = count & 0xFFFF;
        return !is64 && major >= 45
            ? (FileKind.JavaClass, $"CAFEBABEのあとがJavaの版数（major {major}）として妥当")
            : (FileKind.Unknown, "CAFEBABEで始まるが、どちらとしても妥当でない");
    }
}
